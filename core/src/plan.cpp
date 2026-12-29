#include "artcore/plan.hpp"
#include <algorithm>
#include <array>
#include <map>
#include <mutex>
#include "artcore/body.hpp"
#include "artcore/building.hpp"
#include "artcore/creature.hpp"
#include "parallel.hpp"
namespace art {
namespace {
double turn(const Point2& a, const Point2& b, const Point2& c) { return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x); }
std::vector<Point2> hullOf(std::vector<Point2> p) {
    std::sort(p.begin(), p.end(), [](const Point2& a, const Point2& b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
    p.erase(std::unique(p.begin(), p.end(), [](const Point2& a, const Point2& b) { return a.x == b.x && a.y == b.y; }), p.end());
    if (p.size() < 3) return p;
    std::vector<Point2> h(p.size() * 2);
    size_t k = 0;
    for (size_t i = 0; i < p.size(); ++i) { while (k >= 2 && turn(h[k - 2], h[k - 1], p[i]) <= 0) --k; h[k++] = p[i]; }
    for (size_t i = p.size() - 1, t = k + 1; i > 0; --i) { while (k >= t && turn(h[k - 2], h[k - 1], p[i - 1]) <= 0) --k; h[k++] = p[i - 1]; }
    h.resize(k - 1);
    return h;
}
// Los puntos más salientes en muchas direcciones bastan para su contorno desde cualquier lado.
std::vector<Vec3> corners(const std::vector<Vec3>& p, int count) {
    if (p.size() <= size_t(count)) return p;
    std::vector<uint32_t> take;
    for (int i = 0; i < count; ++i) {
        const double z = 1 - (2 * i + 1.0) / count, r = std::sqrt(std::max(0.0, 1 - z * z));   // espiral uniforme en la esfera
        const auto [s, c] = det::sincos(i * 2.399963229728653);
        const Vec3 d{r * c, r * s, z};
        uint32_t best = 0;
        double far_ = -1e300;
        for (uint32_t k = 0; k < p.size(); ++k) { const double v = dot(p[k], d); if (v > far_) { far_ = v; best = k; } }
        take.push_back(best);
    }
    std::sort(take.begin(), take.end());
    take.erase(std::unique(take.begin(), take.end()), take.end());
    std::vector<Vec3> out;
    for (const uint32_t k : take) out.push_back(p[k]);
    return out;
}
// Una escultura se corta en rodajas: así una copa ancha no esconde lo fino que es el tronco.
std::vector<std::vector<Vec3>> slicesOf(const Mesh& m) {
    double lo = 1e300, hi = -1e300;
    for (const Vec3& v : m.pos) { lo = std::min(lo, v.z); hi = std::max(hi, v.z); }
    const int n = hi - lo > 0.35 ? 9 : 1;
    std::vector<std::vector<Vec3>> cut(static_cast<size_t>(n)), out;
    const auto level = [&](uint32_t v) { return size_t(std::clamp(int((m.pos[v].z - lo) / (hi - lo) * n), 0, n - 1)); };
    if (n == 1) cut[0] = m.pos;
    else for (size_t t = 0; t + 2 < m.idx.size(); t += 3) {       // los triángulos del corte cuentan en las dos
        const size_t l[3] = {level(m.idx[t]), level(m.idx[t + 1]), level(m.idx[t + 2])};
        for (int i = 0; i < 3; ++i) {
            if ((i > 0 && l[i] == l[0]) || (i == 2 && l[2] == l[1])) continue;
            for (size_t k = 0; k < 3; ++k) cut[l[i]].push_back(m.pos[m.idx[t + k]]);
        }
    }
    for (const auto& c : cut) if (!c.empty()) out.push_back(corners(c, n == 1 ? 90 : 50));
    return out;
}
std::vector<std::vector<Vec3>> piecesOf(const Shape& s) {
    static std::mutex lock;
    static std::map<std::string, std::vector<std::vector<Vec3>>> memory;    // sin el aumento
    std::vector<std::vector<Vec3>> p;
    {
        const std::lock_guard<std::mutex> g(lock);
        const auto it = memory.find(s.sculpt->key);
        if (it != memory.end()) p = it->second;
    }
    if (p.empty()) {
        const Mesh m = sculptMesh(*s.sculpt);
        if (s.sculpt->land.x > 0) p = {corners(m.pos, 90)}; else p = slicesOf(m);
        const std::lock_guard<std::mutex> g(lock);
        if (memory.size() > 2000) memory.clear();
        memory[s.sculpt->key] = p;
    }
    for (auto& q : p) for (Vec3& v : q) v = {v.x * s.dims.x, v.y * s.dims.y, v.z * s.dims.z};
    return p;
}
std::vector<Vec3> pointsOf(const Shape& s) {
    if (s.type == ShapeType::Slab && s.outline) {
        double x0 = 1e9, x1 = -1e9, z0 = 1e9, z1 = -1e9;
        for (const auto& c : *s.outline) for (const Flat& f : c) { x0 = std::min(x0, f.x); x1 = std::max(x1, f.x); z0 = std::min(z0, f.z); z1 = std::max(z1, f.z); }
        std::vector<Vec3> p;
        size_t n = 0;
        for (const auto& c : *s.outline) n += c.size();
        for (const double y : {0.0, s.dims.y}) {
            if (n > 200) for (int k = 0; k < 4; ++k) p.push_back({(k & 1 ? x1 : x0) * s.dims.x, y, (k & 2 ? z1 : z0) * s.dims.z});
            else for (const auto& c : *s.outline) for (const Flat& f : c) p.push_back({f.x * s.dims.x, y, f.z * s.dims.z});
        }
        return p;
    }
    Shape q = s;
    q.segments = std::min(q.segments, 16);
    return corners(buildMesh(q).pos, 90);
}
// Puntos salientes de la piel, por hueso y en su sistema.
struct Limb { std::string bone; std::vector<Vec3> points; };
std::vector<Limb> limbsOf(const Skin& k) {
    std::vector<std::vector<Vec3>> by(k.bones.size());
    for (size_t v = 0; v < k.pos.size(); ++v)
        for (size_t i = 0; i < 4; ++i)
            if (i == 0 || double(k.weight[v][i]) > 0.2) by[k.bone[v][i]].push_back(k.bones[k.bone[v][i]].inverse.point(k.pos[v]));
    std::vector<Limb> out;
    for (size_t b = 0; b < by.size(); ++b) if (by[b].size() > 3) out.push_back({k.bones[b].name, corners(by[b], k.bones[b].length < 0.06 * k.unit ? 24 : 70)});
    return out;
}
// Mientras no cambie el personaje, su Body o Creature es el mismo objeto.
std::shared_ptr<const std::vector<Limb>> limbs(const Node& n) {
    struct Kept { std::shared_ptr<const void> of; std::shared_ptr<const std::vector<Limb>> limbs; };
    static std::mutex lock;
    static std::vector<Kept> memory;
    const std::shared_ptr<const void> of = n.body ? std::shared_ptr<const void>(n.body) : std::shared_ptr<const void>(n.creature);
    {
        const std::lock_guard<std::mutex> g(lock);
        for (const Kept& k : memory) if (k.of == of) return k.limbs;
    }
    const auto skin = n.body ? bodySkin(*n.body, 0) : creatureSkin(*n.creature, 0);
    const auto made = std::make_shared<const std::vector<Limb>>(limbsOf(*skin));
    const std::lock_guard<std::mutex> g(lock);
    if (memory.size() >= 128) memory.erase(memory.begin(), memory.begin() + 32);
    memory.push_back({of, made});
    return made;
}
bool inside(const std::vector<Point2>& h, const Point2& p, double margin) {
    if (h.size() < 2) return h.size() == 1 && std::fabs(h[0].x - p.x) <= margin && std::fabs(h[0].y - p.y) <= margin;
    for (size_t i = 0, n = h.size(); i < n; ++i) {
        const Point2 &a = h[i], &b = h[(i + 1) % n];
        const double l = std::sqrt((b.x - a.x) * (b.x - a.x) + (b.y - a.y) * (b.y - a.y));
        if (turn(a, b, p) < -margin * std::max(l, 1e-9)) return false;
    }
    if (h.size() == 2) {        // visto de canto: también hay que estar entre sus extremos
        const double dx = h[1].x - h[0].x, dy = h[1].y - h[0].y, l2 = std::max(dx * dx + dy * dy, 1e-18), t = ((p.x - h[0].x) * dx + (p.y - h[0].y) * dy) / l2, e = margin / std::sqrt(l2);
        return t > -e && t < 1 + e;
    }
    return true;
}
bool onEdge(const std::vector<Point2>& h, const Point2& p, double margin) {
    for (size_t i = 0; i < h.size(); ++i) if (inside({h[i], h[(i + 1) % h.size()]}, p, margin)) return true;
    return false;
}
double areaOf(const std::vector<Point2>& h) {
    double a = 0;
    for (size_t i = 2; i < h.size(); ++i) a += turn(h[0], h[i - 1], h[i]);
    return a / 2;
}
}  // namespace
Point2 onPlan(PlanSide side, const Vec3& p) { return side == PlanSide::Top ? Point2{p.x, p.y} : side == PlanSide::Front ? Point2{p.x, p.z} : Point2{p.y, p.z}; }
Id groupOf(const Scene& s, Id id) {
    for (const Node* n = s.find(id); n; n = s.find(n->parent)) {
        id = n->id;
        const Node* over = n->unit && n->parent ? s.find(s.unitOf(n->parent)) : nullptr;
        if (over && over->building && over->building->kind != "terreno") break;
    }
    return id;
}
Plan planOf(const Scene& s) {
    Plan out;
    const std::vector<Node>& nodes = s.nodes();
    const std::vector<Mat4> world = s.worldMatrices();
    std::unordered_map<Id, uint32_t> at;
    // De arriba abajo: el padre siempre está antes que el hijo.
    struct State { bool shown = true, locked = false; Id group = 0; const Building* in = nullptr; bool wall = false; };
    std::vector<State> state(nodes.size());
    std::vector<PlanPiece> found;
    std::vector<std::shared_ptr<const std::vector<Limb>>> skins(nodes.size());
    parallel(nodes.size(), [&](size_t i) { if (nodes[i].skinned() && nodes[i].visible) skins[i] = limbs(nodes[i]); });
    std::vector<std::vector<Vec3>> points;
    // Los huesos de cada personaje, por su nombre.
    std::vector<uint32_t> owner(nodes.size());
    std::unordered_map<uint32_t, std::map<std::string, uint32_t>> bones;
    for (uint32_t i = 0; i < nodes.size(); ++i) {
        const Node& n = nodes[i];
        at[n.id] = i;
        owner[i] = !n.parent || n.unit || n.skinned() || n.jointed || !n.rig.empty() ? i : owner[at.at(n.parent)];
        if (skins[owner[i]]) bones[owner[i]].emplace(n.name, i);
    }
    std::unordered_map<Id, uint32_t> groups;
    for (size_t i = 0; i < nodes.size(); ++i) {
        const Node& n = nodes[i];
        State& t = state[i];
        if (n.parent) t = state[at.at(n.parent)];
        t.shown = t.shown && n.visible;
        t.locked = t.locked || n.locked;
        if (!n.parent || (n.unit && t.in)) { t.group = n.id; t.in = nullptr; t.wall = false; }
        if (n.building) t.in = n.building.get();
        else if (n.unit) t.in = nullptr;
        t.wall = t.wall || n.cut != Node::Cut::No;
        if (!t.shown) continue;
        const auto piece = [&](Id node, std::vector<Vec3> p) {
            const auto g = groups.emplace(t.group, uint32_t(out.groups.size()));
            if (g.second) {
                const Node& r = nodes[at.at(t.group)];
                PlanGroup q;
                q.node = r.id; q.name = r.name; q.color = n.color;
                q.locked = t.locked;
                q.kind = (t.locked && !r.building) || (r.building && r.building->kind == "terreno") ? PlanGroup::Kind::Ground : r.body ? PlanGroup::Kind::Person : r.creature ? PlanGroup::Kind::Animal
                       : r.building ? (r.building->kind == "habitacion" ? PlanGroup::Kind::Room : PlanGroup::Kind::Building) : PlanGroup::Kind::Object;
                if (q.kind == PlanGroup::Kind::Room) q.locked = r.locked;     // sus paredes lo están, pero por el borde se elige entera
                out.groups.push_back(std::move(q));
            }
            PlanPiece q;
            q.node = node; q.group = g.first->second;
            q.color = n.color;
            q.top = -1e300;
            for (const Vec3& v : p) q.top = std::max(q.top, v.z);
            q.line = out.groups[q.group].kind == PlanGroup::Kind::Room && t.wall;
            found.push_back(std::move(q));
            points.push_back(std::move(p));
        };
        if (skins[i]) {
            const double grow = n.creature ? n.size : 1;
            const std::map<std::string, uint32_t>& names = bones.at(uint32_t(i));
            for (const Limb& l : *skins[i]) {
                const auto it = names.find(l.bone);
                const size_t k = it == names.end() ? i : it->second;
                std::vector<Vec3> p = l.points;
                for (Vec3& v : p) v = world[k].point(v * grow);
                piece(nodes[k].id, std::move(p));
            }
        }
        if (n.shape.type != ShapeType::None) {
            const bool carved = n.shape.type == ShapeType::Sculpt && n.shape.sculpt;
            for (std::vector<Vec3>& p : carved ? piecesOf(n.shape) : std::vector<std::vector<Vec3>>{pointsOf(n.shape)}) {
                for (Vec3& v : p) v = world[i].point(v);
                piece(n.id, std::move(p));
            }
            PlanPiece& q = found.back();
            q.busy = n.pattern == "asfalto" || n.pattern == "agua";
            if (n.shape.type == ShapeType::Slab && n.shape.outline && world[i].rotate({0, -1, 0}).z > 0.99)      // una placa tumbada: su forma, con sus entrantes
                for (const auto& c : *n.shape.outline) {
                    q.rings.emplace_back();
                    for (const Flat& f : c) q.rings.back().push_back(onPlan(PlanSide::Top, world[i].point({f.x * n.shape.dims.x, 0, f.z * n.shape.dims.z})));
                }
        }
    }
    parallel((found.size() + 255) / 256, [&](size_t part) {
        for (size_t i = part * 256; i < std::min(found.size(), (part + 1) * 256); ++i)
            for (size_t k = 0; k < 3; ++k) {
                std::vector<Point2> q;
                q.reserve(points[i].size());
                for (const Vec3& v : points[i]) q.push_back(onPlan(PlanSide(k), v));
                if (k == 0 && !found[i].rings.empty()) { q.clear(); for (const auto& r : found[i].rings) q.insert(q.end(), r.begin(), r.end()); }
                found[i].hull[k] = hullOf(std::move(q));
            }
    });
    // Juntas las de cada grupo y, dentro de él, las que quedan ocultas por otra mayor.
    std::stable_sort(found.begin(), found.end(), [](const PlanPiece& a, const PlanPiece& b) { return a.group < b.group; });
    for (size_t i = 0; i < found.size();) {
        size_t e = i;
        while (e < found.size() && found[e].group == found[i].group) ++e;
        PlanGroup& g = out.groups[found[i].group];
        g.first = i; g.count = e - i;
        for (size_t k = 0; k < 3; ++k) {
            g.lo[k] = {1e300, 1e300}; g.hi[k] = {-1e300, -1e300};
            std::vector<std::pair<double, size_t>> big;
            for (size_t j = i; j < e; ++j) {
                for (const Point2& p : found[j].hull[k]) {
                    g.lo[k] = {std::min(g.lo[k].x, p.x), std::min(g.lo[k].y, p.y)};
                    g.hi[k] = {std::max(g.hi[k].x, p.x), std::max(g.hi[k].y, p.y)};
                }
                big.push_back({areaOf(found[j].hull[k]), j});
            }
            std::stable_sort(big.begin(), big.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
            if (k == 0 && g.kind != PlanGroup::Kind::Person) if (const Node* n = s.find(found[big[0].second].node); n && n->shape.type != ShapeType::None) g.color = n->color;
            if (g.kind == PlanGroup::Kind::Room) {      // de una habitación, solo sus paredes, suelo y techo
                for (size_t j = i; j < e; ++j) found[j].inner[k] = !found[j].line;
                continue;
            }
            for (size_t a = 1; a < big.size(); ++a)
                for (size_t b = 0; b < std::min<size_t>(a, 12) && !found[big[a].second].inner[k]; ++b) {
                    const auto& in = found[big[a].second].hull[k];
                    found[big[a].second].inner[k] = std::all_of(in.begin(), in.end(), [&](const Point2& p) { return inside(found[big[b].second].hull[k], p, 1e-6); });
                }
        }
        const size_t t = size_t(PlanSide::Top), v = size_t(PlanSide::Front);
        g.floor = (g.kind == PlanGroup::Kind::Ground || g.kind == PlanGroup::Kind::Object) && g.hi[v].y - g.lo[v].y < 1 && std::min(g.hi[t].x - g.lo[t].x, g.hi[t].y - g.lo[t].y) > 6;
        if (g.floor) for (size_t j = i; j < e; ++j) if (const Node* n = s.find(found[j].node)) found[j].label = n->name;
        i = e;
    }
    out.pieces = std::move(found);
    return out;
}
const PlanGroup* Plan::find(Id group) const {
    for (const PlanGroup& g : groups) if (g.node == group) return &g;
    return nullptr;
}
bool Plan::bounds(PlanSide s, Point2& lo, Point2& hi) const {
    const size_t k = size_t(s);
    bool any = false;
    lo = {1e300, 1e300}; hi = {-1e300, -1e300};
    for (const bool floors : {false, true}) {
        for (const PlanGroup& g : groups) {
            if (g.kind == PlanGroup::Kind::Ground || g.floor != floors) continue;
            lo = {std::min(lo.x, g.lo[k].x), std::min(lo.y, g.lo[k].y)};
            hi = {std::max(hi.x, g.hi[k].x), std::max(hi.y, g.hi[k].y)};
            any = true;
        }
        if (any) break;
    }
    return any;
}
void Plan::reachBorders(Point2& lo, Point2& hi, double reach) const {
    const Point2 mid{(lo.x + hi.x) / 2, (lo.y + hi.y) / 2};
    for (const PlanGroup& g : groups) {
        if (!g.floor || g.count < 2) continue;
        double base = 1e300;                             // la parte de más abajo es el fondo: su borde es el fin del mundo
        for (size_t i = g.first; i < g.first + g.count; ++i) base = std::min(base, pieces[i].top);
        for (size_t i = g.first; i < g.first + g.count; ++i) {
            const auto& h = pieces[i].hull[0];
            if (pieces[i].top <= base || h.size() < 3 || inside(h, mid, 0)) continue;
            Point2 best;
            double least = 1e300;
            for (size_t k = 0; k < h.size(); ++k) {
                const Point2 &a = h[k], &b = h[(k + 1) % h.size()];
                const double dx = b.x - a.x, dy = b.y - a.y, t = std::clamp(((mid.x - a.x) * dx + (mid.y - a.y) * dy) / std::max(dx * dx + dy * dy, 1e-12), 0.0, 1.0);
                const Point2 p{a.x + dx * t, a.y + dy * t};
                const double d = std::sqrt((p.x - mid.x) * (p.x - mid.x) + (p.y - mid.y) * (p.y - mid.y));
                if (d < least) { least = d; best = p; }
            }
            if (least > reach) continue;
            lo = {std::min(lo.x, best.x), std::min(lo.y, best.y)};
            hi = {std::max(hi.x, best.x), std::max(hi.y, best.y)};
        }
    }
}
Id Plan::pick(PlanSide s, const Point2& p, double margin, Id prefer) const {
    const size_t k = size_t(s);
    const PlanGroup* best = nullptr;
    const PlanPiece* piece = nullptr;
    for (const PlanGroup& g : groups) {
        if (g.locked || p.x < g.lo[k].x - margin || p.x > g.hi[k].x + margin || p.y < g.lo[k].y - margin || p.y > g.hi[k].y + margin) continue;
        if (best && best->node == prefer) break;
        if (best && g.node != prefer && g.area(s) >= best->area(s)) continue;
        const PlanPiece* hit = nullptr;
        double least = 1e300;
        for (size_t i = g.first; i < g.first + g.count; ++i) {      // la pieza más pequeña: la puerta antes que la pared
            const double a = areaOf(pieces[i].hull[k]);
            // Una habitación se elige por sus paredes: dentro están los muebles.
            const bool room = g.kind == PlanGroup::Kind::Room;
            if (room && pieces[i].inner[k]) continue;
            if (a < least && (room ? onEdge(pieces[i].hull[k], p, margin) : inside(pieces[i].hull[k], p, margin))) { least = a; hit = &pieces[i]; }
        }
        if (hit) { best = &g; piece = hit; }
    }
    return piece ? piece->node : 0;
}
}  // namespace art
