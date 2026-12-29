#include "artcore/i18n.hpp"
#include "artcore/terrain.hpp"
#include <algorithm>
#include <cmath>
#include <functional>
#include <set>
#include <stdexcept>
#include <unordered_map>
#include "artcore/detmath.hpp"
#include "artcore/project.hpp"
namespace art {
namespace {
[[noreturn]] void bad(const std::string& m) { throw std::runtime_error("terreno: " + m); }
constexpr double kFar = 1500;                       // hasta aquí llega el suelo: a la vista, el horizonte
constexpr double kEndless = 420;                    // cuánto siguen las calles sin fin
constexpr double kLayer = 0.003;                    // cada zona, un poco por encima de la anterior
constexpr double kKerb = 0.16, kStep = 0.14;        // ancho del bordillo y alto de la acera
double sq(double v) { return v * v; }
double dist(const Point2& a, const Point2& b) { return std::sqrt(sq(a.x - b.x) + sq(a.y - b.y)); }
// Curva que pasa por todos los puntos, sin lazos aunque estén a distancias desiguales.
std::vector<Point2> smooth(const std::vector<Point2>& p, bool closed) {
    const size_t n = p.size();
    if (n < 3) return p;
    std::vector<Point2> out;
    const auto at = [&](long i) -> Point2 {
        if (closed) return p[size_t((i % long(n) + long(n)) % long(n))];
        if (i < 0) return {2 * p[0].x - p[1].x, 2 * p[0].y - p[1].y};
        if (i >= long(n)) return {2 * p[n - 1].x - p[n - 2].x, 2 * p[n - 1].y - p[n - 2].y};
        return p[size_t(i)];
    };
    for (long i = 0; i < long(closed ? n : n - 1); ++i) {
        const Point2 a = at(i - 1), b = at(i), c = at(i + 1), d = at(i + 2);
        const auto knot = [](const Point2& u, const Point2& v) { return std::max(std::sqrt(dist(u, v)), 1e-4); };
        const double t1 = knot(a, b), t2 = t1 + knot(b, c), t3 = t2 + knot(c, d);
        const int steps = std::clamp(int(dist(b, c) / 0.8), 4, 24);
        for (int k = 0; k < steps; ++k) {
            const double t = t1 + (t2 - t1) * k / steps;
            const auto mix = [&](const Point2& u, const Point2& v, double s, double e) { const double w = (t - s) / (e - s); return Point2{u.x + (v.x - u.x) * w, u.y + (v.y - u.y) * w}; };
            const Point2 l = mix(a, b, 0, t1), m = mix(b, c, t1, t2), r = mix(c, d, t2, t3);
            out.push_back(mix(mix(l, m, 0, t2), mix(m, r, t1, t3), t1, t2));
        }
    }
    if (!closed) out.push_back(p.back());
    return out;
}
// Quita los puntos que no cambian la forma en más de "tolerance" metros.
void simplify(const std::vector<Point2>& p, size_t a, size_t b, double tolerance, std::vector<char>& keep) {
    std::vector<std::pair<size_t, size_t>> todo{{a, b}};
    while (!todo.empty()) {
        const auto [i, j] = todo.back();
        todo.pop_back();
        double most = 0;
        size_t at = i;
        const double dx = p[j].x - p[i].x, dy = p[j].y - p[i].y, l2 = dx * dx + dy * dy;
        for (size_t k = i + 1; k < j; ++k) {
            const double t = l2 > 0 ? std::clamp(((p[k].x - p[i].x) * dx + (p[k].y - p[i].y) * dy) / l2, 0.0, 1.0) : 0;
            const double d = dist(p[k], {p[i].x + dx * t, p[i].y + dy * t});
            if (d > most) { most = d; at = k; }
        }
        if (most <= tolerance) continue;
        keep[at] = 1;
        todo.push_back({i, at});
        todo.push_back({at, j});
    }
}
std::vector<Point2> simplified(const std::vector<Point2>& ring, double tolerance) {
    if (ring.size() < 5) return ring;
    size_t far_ = 0;
    for (size_t i = 1; i < ring.size(); ++i) if (dist(ring[i], ring[0]) > dist(ring[far_], ring[0])) far_ = i;
    std::vector<Point2> p = ring;
    p.push_back(ring[0]);
    std::vector<char> keep(p.size(), 0);
    keep[0] = keep[far_] = 1;
    simplify(p, 0, far_, tolerance, keep);
    simplify(p, far_, p.size() - 1, tolerance, keep);
    std::vector<Point2> out;
    for (size_t i = 0; i + 1 < p.size(); ++i) if (keep[i]) out.push_back(p[i]);
    return out;
}
struct Box { double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300; void take(const Point2& p, double pad) { x0 = std::min(x0, p.x - pad); y0 = std::min(y0, p.y - pad); x1 = std::max(x1, p.x + pad); y1 = std::max(y1, p.y + pad); } };
using Field = std::function<double(double, double)>;
// Contornos de la zona donde un campo de distancias es negativo. Solo mira cerca de sus bordes.
std::vector<std::vector<Point2>> contours(const Field& f, const Box& b, double cell) {
    constexpr int B = 16;
    std::vector<std::vector<Point2>> out;
    if (!(b.x1 > b.x0 && b.y1 > b.y0)) return out;
    const int nx = int(std::ceil((b.x1 - b.x0) / cell)) + 2, ny = int(std::ceil((b.y1 - b.y0) / cell)) + 2;
    const double ox = b.x0 - cell, oy = b.y0 - cell;
    // Cada segmento va de un lado de la celda a otro, con lo de dentro a su izquierda.
    struct Next { uint64_t to; Point2 at; };
    std::unordered_map<uint64_t, Next> link;
    std::vector<uint64_t> order;
    const auto key = [&](int x, int y, int up) { return (uint64_t(y) * uint64_t(nx + 2) + uint64_t(x)) * 2 + uint64_t(up); };
    std::vector<double> v(size_t(B + 1) * size_t(B + 1));
    // Bloques que puede cruzar el borde: se parte en cuatro el terreno, y se deja lo que queda lejos.
    std::vector<std::pair<int, int>> blocks;
    int whole = B;
    while (whole < std::max(nx, ny)) whole *= 2;
    const std::function<void(int, int, int)> look = [&](int x, int y, int size) {
        if (x >= nx || y >= ny || std::fabs(f(ox + (x + size * 0.5) * cell, oy + (y + size * 0.5) * cell)) > size * cell * 0.7072 + cell) return;
        if (size <= B) { blocks.push_back({x, y}); return; }
        for (int q = 0; q < 4; ++q) look(x + (q & 1) * size / 2, y + (q >> 1) * size / 2, size / 2);
    };
    look(0, 0, whole);
    for (const auto& [bx, by] : blocks) {
        for (int y = 0; y <= B; ++y) for (int x = 0; x <= B; ++x) v[size_t(y * (B + 1) + x)] = f(ox + (bx + x) * cell, oy + (by + y) * cell);
        for (int y = 0; y < B; ++y)
            for (int x = 0; x < B; ++x) {
                const double c[4] = {v[size_t(y * (B + 1) + x)], v[size_t(y * (B + 1) + x + 1)], v[size_t((y + 1) * (B + 1) + x + 1)], v[size_t((y + 1) * (B + 1) + x)]};
                const int in = (c[0] < 0) | (c[1] < 0) << 1 | (c[2] < 0) << 2 | (c[3] < 0) << 3;
                if (in == 0 || in == 15) continue;
                const int gx = bx + x, gy = by + y;
                const uint64_t side[4] = {key(gx, gy, 0), key(gx + 1, gy, 1), key(gx, gy + 1, 0), key(gx, gy, 1)};
                const Point2 q[4] = {{ox + gx * cell, oy + gy * cell}, {ox + (gx + 1) * cell, oy + gy * cell}, {ox + (gx + 1) * cell, oy + (gy + 1) * cell}, {ox + gx * cell, oy + (gy + 1) * cell}};
                const auto cut = [&](int e) { const int a = e, d = (e + 1) & 3; const double t = c[a] / (c[a] - c[d]); return Point2{q[a].x + (q[d].x - q[a].x) * t, q[a].y + (q[d].y - q[a].y) * t}; };
                // Se sale de la zona por el lado donde se pasa de dentro a fuera, en sentido antihorario.
                int out_[2], in_[2], no = 0, ni = 0;
                for (int e = 0; e < 4; ++e) {
                    const bool a = c[e] < 0, d = c[(e + 1) & 3] < 0;
                    if (a && !d) out_[no++] = e;
                    if (!a && d) in_[ni++] = e;
                }
                const bool joined = no == 2 && c[0] + c[1] + c[2] + c[3] < 0;     // dos esquinas opuestas dentro: ¿unidas?
                for (int i = 0; i < no; ++i) {
                    int j = in_[no == 1 ? 0 : i];
                    if (no == 2) j = joined ? (out_[i] + 1) & 3 : (out_[i] + 3) & 3;
                    if (link.emplace(side[out_[i]], Next{side[j], cut(out_[i])}).second) order.push_back(side[out_[i]]);
                }
            }
        }
    for (const uint64_t start : order) {
        std::vector<Point2> ring;
        for (uint64_t at = start;;) {
            const auto it = link.find(at);
            if (it == link.end()) break;
            ring.push_back(it->second.at);
            at = it->second.to;
            link.erase(it);
        }
        ring = simplified(ring, 0.012);
        if (ring.size() >= 3 && std::fabs(landArea(ring)) > 0.02) out.push_back(std::move(ring));
    }
    return out;
}
double smoothMin(double a, double b, double k) { const double h = std::max(k - std::fabs(a - b), 0.0) / k; return std::min(a, b) - h * h * k * 0.25; }

// Distancia a una calle: con los extremos cortados en recto y los codos redondeados.
struct Way {
    std::vector<Point2> line;
    double half = 3.5, walk = 0;
    const LandItem* item = nullptr;
    mutable size_t last = 0;
    double distance(double x, double y, double out) const {              // out: metros añadidos a cada lado
        double best = 1e300;
        size_t win = last;
        const size_t n = line.size();
        // El último tramo que ganó suele volver a ganar: con él delante se descartan casi todos los demás.
        for (size_t k = 0; k < n; ++k) {
            const size_t i = k ? k - 1 : std::min(last, n - 2);
            if (k && i == last) continue;
            const Point2 &a = line[i], &b = line[i + 1];
            // Ni en el mejor caso queda más cerca que lo ya visto.
            const double ax = std::max({a.x - x, x - b.x, b.x - x, x - a.x}) - std::fabs(a.x - b.x), ay = std::max({a.y - y, y - b.y, b.y - y, y - a.y}) - std::fabs(a.y - b.y);
            if (best < 1e299 && std::max(ax, ay) - half - out > best) continue;
            const double dx = b.x - a.x, dy = b.y - a.y, l = std::sqrt(dx * dx + dy * dy);
            if (l < 1e-9) continue;
            const double t = ((x - a.x) * dx + (y - a.y) * dy) / l, side = std::fabs((x - a.x) * dy - (y - a.y) * dx) / l - half - out;
            double d;
            if (t < 0 && i == 0) d = side > 0 ? std::sqrt(side * side + t * t) : std::max(side, -t);
            else if (t > l && i + 2 == n) d = side > 0 ? std::sqrt(side * side + sq(t - l)) : std::max(side, t - l);
            else if (t < 0) d = std::sqrt(sq(x - a.x) + sq(y - a.y)) - half - out;
            else if (t > l) d = std::sqrt(sq(x - b.x) + sq(y - b.y)) - half - out;
            else d = std::max(side, std::max(i == 0 ? -t : -1e300, i + 2 == n ? t - l : -1e300));
            if (d < best) { best = d; win = i; }
        }
        last = win;
        return best;
    }
};
double ringDistance(const std::vector<Point2>& r, double x, double y) {
    double best = 1e300;
    bool in = false;
    for (size_t i = 0, j = r.size() - 1; i < r.size(); j = i++) {
        const Point2 &a = r[j], &b = r[i];
        const double dx = b.x - a.x, dy = b.y - a.y, t = std::clamp(((x - a.x) * dx + (y - a.y) * dy) / std::max(dx * dx + dy * dy, 1e-18), 0.0, 1.0);
        best = std::min(best, sq(x - a.x - dx * t) + sq(y - a.y - dy * t));
        if ((a.y > y) != (b.y > y) && x < a.x + (y - a.y) / (b.y - a.y) * dx) in = !in;
    }
    return in ? -std::sqrt(best) : std::sqrt(best);
}
Json pointsJson(const std::vector<Point2>& p) { Json a = Json::array(); for (const Point2& q : p) { a.push(q.x); a.push(q.y); } return a; }
double limited(const Json& j, const char* k, double def, double lo, double hi) { const double v = j.number(k, def); if (!(v >= lo - 1e-9 && v <= hi + 1e-9)) bad(std::string(tr("valor fuera de rango en ")) + k); return v; }
bool known(const std::string& key) { for (const LandMaterial& m : landMaterials()) if (key == m.key) return true; return false; }
const char* const kKinds[] = {"zona", "hasta", "calle", "paso"};
}  // namespace

const std::vector<LandMaterial>& landMaterials() {
    static const std::vector<LandMaterial> t = {
        {"cesped", "Césped", {156, 204, 116}, "hierba", 1, {}}, {"pradera", "Pradera seca", {196, 190, 112}, "hierba", 1, {}}, {"bosque", "Suelo de bosque", {112, 134, 74}, "hierba", 1.4, {}},
        {"tierra", "Tierra", {178, 138, 96}, "arena", 1, {}}, {"arena", "Arena", {236, 211, 162}, "arena", 1, {}}, {"arena_mojada", "Arena mojada", {201, 173, 128}, "arena", 1, {}}, {"grava", "Grava", {186, 180, 168}, "asfalto", 0.6, {}},
        {"piedra", "Piedra", {176, 170, 158}, "piedra", 1.6, {}}, {"adoquin", "Adoquines", {168, 156, 138}, "adoquin", 1, {}}, {"baldosa", "Baldosas", {204, 200, 190}, "baldosa", 1.6, {}}, {"losa", "Losas de acera", {169, 166, 158}, "piedra", 2.2, {}},
        {"asfalto", "Asfalto", {85, 88, 92}, "asfalto", 1, {}}, {"hormigon", "Hormigón", {190, 190, 186}, "yeso", 1, {}}, {"madera", "Madera", {176, 128, 82}, "madera", 1, {}}, {"cancha", "Pista de deporte", {190, 96, 70}, "", 1, {}},
        {"agua", "Agua", {47, 143, 174}, "agua", 1, {}}, {"rio", "Agua de río o lago", {84, 150, 158}, "agua", 0.7, {}}, {"nieve", "Nieve", {240, 245, 250}, "yeso", 1, {}}, {"lava", "Lava", {232, 92, 34}, "agua", 1, {}}, {"noche", "Suelo lunar", {150, 150, 158}, "roca", 2, {}}};
    return t;
}
const LandMaterial& landMaterial(const std::string& key) { for (const LandMaterial& m : landMaterials()) if (key == m.key) return m; return landMaterials().front(); }
double landArea(const std::vector<Point2>& r) { double a = 0; for (size_t i = 0, j = r.size() - 1; i < r.size(); j = i++) a += r[j].x * r[i].y - r[i].x * r[j].y; return a / 2; }
bool crossesItself(const std::vector<Point2>& r) {
    const size_t n = r.size();
    const auto side = [](const Point2& a, const Point2& b, const Point2& c) { return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x); };
    for (size_t i = 0; i < n; ++i)
        for (size_t j = i + 2; j < n; ++j) {
            if (i == 0 && j + 1 == n) continue;                      // lados vecinos
            const Point2 &a = r[i], &b = r[(i + 1) % n], &c = r[j], &d = r[(j + 1) % n];
            if (std::max(a.x, b.x) < std::min(c.x, d.x) || std::max(c.x, d.x) < std::min(a.x, b.x) || std::max(a.y, b.y) < std::min(c.y, d.y) || std::max(c.y, d.y) < std::min(a.y, b.y)) continue;
            if (side(a, b, c) * side(a, b, d) < 0 && side(c, d, a) * side(c, d, b) < 0) return true;
        }
    return false;
}
std::vector<Point2> landLine(const LandItem& i) { return i.curved ? smooth(i.points, i.kind == LandItem::Kind::Zone) : i.points; }
std::vector<Point2> roadLine(const LandItem& i) {
    std::vector<Point2> l = landLine(i);
    l.erase(std::unique(l.begin(), l.end(), [](const Point2& a, const Point2& b) { return dist(a, b) < 1e-6; }), l.end());
    if (!i.endless || l.size() < 2) return l;
    const auto more = [](const Point2& from, const Point2& to) { const double d = dist(from, to); return Point2{to.x + (to.x - from.x) / d * kEndless, to.y + (to.y - from.y) / d * kEndless}; };
    const Point2 a = more(l[1], l[0]), b = more(l[l.size() - 2], l.back());
    l.insert(l.begin(), a);
    l.push_back(b);
    return l;
}
bool crossingSpot(const Terrain& t, const LandItem& i, CrossingSpot& out) {
    if (i.points.empty()) return false;
    const Point2 p = i.points[0];
    double least = 1e300;
    for (const LandItem& w : t.items) {
        if (w.kind != LandItem::Kind::Road) continue;
        const std::vector<Point2> line = roadLine(w);
        for (size_t k = 0; k + 1 < line.size(); ++k) {
            const Point2 &a = line[k], &b = line[k + 1];
            const double l = std::max(dist(a, b), 1e-9), s = std::clamp(((p.x - a.x) * (b.x - a.x) + (p.y - a.y) * (b.y - a.y)) / (l * l), 0.0, 1.0);
            const Point2 q{a.x + (b.x - a.x) * s, a.y + (b.y - a.y) * s};
            if (dist(p, q) < least) { least = dist(p, q); out = {q, {(b.x - a.x) / l, (b.y - a.y) / l}, w.width / 2}; }
        }
    }
    return least <= out.half + 6;
}
std::vector<Point2> landOutline(const LandItem& i) {
    std::vector<Point2> p = landLine(i);
    if (i.kind != LandItem::Kind::Beyond || p.size() < 2) return p;
    // Los dos extremos siguen rectos hasta el horizonte y se cierra por la izquierda.
    const auto leave = [](const Point2& from, const Point2& to) {
        const double l = std::max(dist(from, to), 1e-9), ux = (to.x - from.x) / l, uy = (to.y - from.y) / l;
        const double b = to.x * ux + to.y * uy, c = to.x * to.x + to.y * to.y - kFar * kFar;
        const double t = std::max(-b + std::sqrt(std::max(b * b - c, 0.0)), 1.0);
        return Point2{to.x + ux * t, to.y + uy * t};
    };
    const Point2 end = leave(p[p.size() - 2], p.back()), start = leave(p[1], p[0]);
    double a0 = det::atan2(end.y, end.x), a1 = det::atan2(start.y, start.x);
    while (a1 <= a0) a1 += 2 * kPi;
    std::vector<Point2> out{start};
    out.insert(out.end(), p.begin(), p.end());
    out.push_back(end);
    const int n = std::max(2, int((a1 - a0) / 0.2));
    for (int k = 1; k < n; ++k) { const auto [s, c] = det::sincos(a0 + (a1 - a0) * k / n); out.push_back({c * kFar, s * kFar}); }
    return out;
}
Json Terrain::toJson() const {
    Json o = Json::object(), a = Json::array();
    o.set("base", base);
    if (tinted) o.set("color", colorToJson(color));
    for (const LandItem& i : items) {
        Json k = Json::object();
        k.set("kind", kKinds[int(i.kind)]); k.set("name", i.name);
        if (i.kind != LandItem::Kind::Crossing) k.set("material", i.material);
        k.set("points", pointsJson(i.points));
        if (i.curved) k.set("curved", true);
        if (i.tinted) k.set("color", colorToJson(i.color));
        if (i.edge > 0) { k.set("edge", i.edge); k.set("edgeMaterial", i.edgeMaterial); }
        if (i.kind == LandItem::Kind::Road) { k.set("width", i.width); k.set("walk", i.walk); k.set("lines", i.lines); if (i.endless) k.set("endless", true); }
        a.push(std::move(k));
    }
    o.set("items", std::move(a));
    return o;
}
Terrain Terrain::fromJson(const Json& j) {
    Terrain t;
    t.base = j.string("base", t.base);
    if (!known(t.base)) bad(tr("material desconocido: ") + t.base);
    if ((t.tinted = !j["color"].isNull())) t.color = colorFromJson(j["color"], {});
    if (j["items"].isNull()) return t;
    if (j["items"].items().size() > 400) bad(tr("demasiadas zonas"));
    for (const Json& k : j["items"].items()) {
        LandItem i;
        const std::string kind = k.string("kind", "zona");
        const auto at = std::find(std::begin(kKinds), std::end(kKinds), kind);
        if (at == std::end(kKinds)) bad(tr("elemento desconocido: ") + kind);
        i.kind = LandItem::Kind(at - std::begin(kKinds));
        i.name = k.string("name", "");
        if (i.name.size() > 200) bad(tr("nombre demasiado largo"));
        i.material = k.string("material", i.kind == LandItem::Kind::Road ? "asfalto" : "cesped");
        i.edgeMaterial = k.string("edgeMaterial", i.edgeMaterial);
        if (!known(i.material) || !known(i.edgeMaterial)) bad(tr("material desconocido en ") + i.name);
        const auto& p = k["points"].items();
        if (p.size() % 2 || p.size() > 1000 || p.size() / 2 < i.least()) bad(tr("puntos no válidos en ") + i.name);
        for (size_t q = 0; q < p.size(); q += 2) {
            i.points.push_back({p[q].number(), p[q + 1].number()});
            if (!(std::fabs(i.points.back().x) <= kFar && std::fabs(i.points.back().y) <= kFar)) bad(tr("punto demasiado lejos en ") + i.name);
        }
        i.curved = k.boolean("curved", false);
        if ((i.tinted = !k["color"].isNull())) i.color = colorFromJson(k["color"], {});
        i.edge = limited(k, "edge", 0, 0, 20);
        i.width = limited(k, "width", 7, 0.3, 60);
        i.walk = limited(k, "walk", 2, 0, 20);
        i.lines = k.boolean("lines", true);
        i.endless = k.boolean("endless", false);
        t.items.push_back(std::move(i));
    }
    return t;
}
std::vector<Node> terrainNodes(const Terrain& t) {
    std::vector<Node> out;
    std::set<std::string> used;
    // Placa horizontal con la cara buena hacia arriba: el contorno (x, z) pasa a (x, y).
    const auto plate = [&](std::string name, const std::vector<std::vector<Point2>>& rings, double top, double thick, const LandMaterial& m, const Color* tint) {
        if (rings.empty()) return;
        Contours c;
        for (const auto& r : rings) { c.emplace_back(); for (const Point2& p : r) c.back().push_back({p.x, p.y}); }
        Node n;
        for (int k = 2; !used.insert(name).second; ++k) { const size_t cut = name.find(" ("); name = name.substr(0, cut) + " (" + std::to_string(k) + ")"; }
        n.name = std::move(name);
        n.made = true;
        n.castShadow = false;
        n.local = {Quat::euler(rad(-90), 0, 0), {0, 0, top}};
        n.shape = {ShapeType::Slab, {1, thick, 1}, 4, std::make_shared<const Contours>(std::move(c)), nullptr};
        n.color = tint ? *tint : m.color;
        n.pattern = m.pattern;
        n.patternSize = m.size;
        out.push_back(std::move(n));
    };
    {
        Node n;
        n.name = "suelo";
        used.insert(n.name);
        n.made = true;
        n.castShadow = false;
        n.shape = {ShapeType::Plane, {2 * kFar, 2 * kFar, 0}, 4, nullptr, nullptr};
        const LandMaterial& m = landMaterial(t.base);
        n.color = t.tinted ? t.color : m.color;
        n.pattern = m.pattern;
        n.patternSize = m.size;
        out.push_back(std::move(n));
    }
    double z = 0;
    for (const LandItem& i : t.items) {
        if ((i.kind != LandItem::Kind::Zone && i.kind != LandItem::Kind::Beyond) || i.points.size() < i.least()) continue;
        const std::vector<Point2> ring = landOutline(i);
        if (std::fabs(landArea(ring)) < 1e-3) continue;
        if (i.edge > 0) {
            Box b;
            std::vector<Point2> near_ = ring;
            if (i.kind == LandItem::Kind::Beyond) {                  // solo su línea, no el arco del horizonte
                std::vector<Point2> l = landLine(i);
                Way w;
                l.front() = {l[0].x + (l[0].x - l[1].x) / std::max(dist(l[0], l[1]), 1e-9) * kEndless, l[0].y + (l[0].y - l[1].y) / std::max(dist(l[0], l[1]), 1e-9) * kEndless};
                const Point2 e = l.back(), d = l[l.size() - 2];
                l.back() = {e.x + (e.x - d.x) / std::max(dist(e, d), 1e-9) * kEndless, e.y + (e.y - d.y) / std::max(dist(e, d), 1e-9) * kEndless};
                w.line = l; w.half = i.edge;
                for (const Point2& p : l) b.take(p, i.edge + 1);
                plate("orilla de " + i.name, contours([&](double x, double y) { return w.distance(x, y, 0); }, b, std::clamp(i.edge * 0.5, 0.3, 1.0)), z += kLayer, 0.02, landMaterial(i.edgeMaterial), nullptr);
            } else {
                for (const Point2& p : ring) b.take(p, i.edge + 1);
                const double cell = std::clamp(std::max(b.x1 - b.x0, b.y1 - b.y0) / 500, std::clamp(i.edge * 0.5, 0.2, 0.5), 2.0);
                plate("orilla de " + i.name, contours([&](double x, double y) { return ringDistance(ring, x, y) - i.edge; }, b, cell), z += kLayer, 0.02, landMaterial(i.edgeMaterial), nullptr);
            }
        }
        plate(i.name.empty() ? "zona" : i.name, {ring}, z += kLayer, 0.02, landMaterial(i.material), i.tinted ? &i.color : nullptr);
    }
    // Calles: todas a la vez, y así los cruces salen solos.
    std::vector<Way> ways;
    for (const LandItem& i : t.items) {
        if (i.kind != LandItem::Kind::Road || i.points.size() < 2) continue;
        Way w;
        w.line = roadLine(i);
        if (w.line.size() < 2) continue;
        w.half = i.width / 2;
        w.walk = i.walk;
        w.item = &i;
        ways.push_back(std::move(w));
    }
    if (ways.empty()) return out;
    Box all;
    for (const Way& w : ways) for (const Point2& p : w.line) all.take(p, w.half + w.walk + 2);
    const double cell = std::clamp(std::max(all.x1 - all.x0, all.y1 - all.y0) / 1800, 0.35, 0.8);
    const auto together = [&](const std::vector<const Way*>& list, bool walks) -> Field {
        return [list, walks](double x, double y) {
            double d = 1e300;
            for (const Way* w : list) { const double q = w->distance(x, y, walks ? w->walk : 0); d = d > 1e299 ? q : smoothMin(d, q, 2.5); }   // esquinas redondeadas
            return d;
        };
    };
    std::vector<const Way*> each, sided;
    std::vector<std::string> kinds;
    for (const Way& w : ways) {
        each.push_back(&w);
        if (w.walk > 0) sided.push_back(&w);
        const std::string k = w.item->material + (w.item->tinted ? colorToJson(w.item->color).string() : "");
        if (std::find(kinds.begin(), kinds.end(), k) == kinds.end()) kinds.push_back(k);
    }
    const Field road = together(each, false);
    // Un camino de tierra que llega a una calle queda por debajo de ella.
    std::stable_sort(kinds.begin(), kinds.end(), [](const std::string& a, const std::string& b) { return (a.rfind("asfalto", 0) == 0) < (b.rfind("asfalto", 0) == 0); });
    for (const std::string& k : kinds) {
        std::vector<const Way*> mine;
        for (const Way& w : ways) if (w.item->material + (w.item->tinted ? colorToJson(w.item->color).string() : "") == k) mine.push_back(&w);
        const LandItem& i = *mine[0]->item;
        const double under = std::any_of(mine.begin(), mine.end(), [](const Way* w) { return w->walk > 0; }) ? 0.1 : 0;      // entra un poco bajo el bordillo
        plate(mine.size() == 1 && !i.name.empty() ? i.name : landMaterial(i.material).label, contours([f = together(mine, false), under](double x, double y) { return f(x, y) - under; }, all, cell), z += kLayer, 0.02, landMaterial(i.material), i.tinted ? &i.color : nullptr);
        if (i.material == "asfalto") out.back().joinOutline = true;          // sin línea alrededor de lo pintado
    }
    if (!sided.empty()) {
        const Field walk = together(sided, true);
        // El bordillo es lo que asoma de una placa más ancha bajo las losas: una tira tan fina no saldría entera.
        const Color kerb{201, 198, 189};
        plate("bordillo", contours([&](double x, double y) { return std::max(walk(x, y) + 0.05, -road(x, y)); }, all, cell), kStep, kStep + 0.05, landMaterial("hormigon"), &kerb);
        plate("acera", contours([&](double x, double y) { return std::max(walk(x, y), kKerb - road(x, y)); }, all, cell), kStep + 0.004, kStep + 0.05, landMaterial("losa"), nullptr);
    }
    // Rayas y pasos de cebra
    const Color white{233, 233, 226};
    z += kLayer;
    std::vector<std::vector<Point2>> zebra, dashes;
    std::vector<Point2> stops;
    const auto bar = [](std::vector<std::vector<Point2>>& to, const Point2& c, double ux, double uy, double along, double across) {
        const double a = along / 2, b = across / 2;
        to.push_back({{c.x - ux * a + uy * b, c.y - uy * a - ux * b}, {c.x + ux * a + uy * b, c.y + uy * a - ux * b}, {c.x + ux * a - uy * b, c.y + uy * a + ux * b}, {c.x - ux * a - uy * b, c.y - uy * a + ux * b}});
    };
    for (const LandItem& i : t.items) {
        CrossingSpot q;
        if (i.kind != LandItem::Kind::Crossing || !crossingSpot(t, i, q)) continue;
        const int n = std::max(2, int(q.half * 2 / 1.0));
        for (int k = 0; k < n; ++k) { const double o = (k + 0.5) / n * q.half * 2 - q.half; bar(zebra, {q.at.x - q.along.y * o, q.at.y + q.along.x * o}, q.along.x, q.along.y, 3.0, q.half * 2 / n * 0.52); }
        stops.push_back(q.at);
    }
    for (const Way& w : ways) {
        if (!w.item->lines || w.item->material != "asfalto") continue;
        double carry = 2;
        for (size_t k = 0; k + 1 < w.line.size(); ++k) {
            const Point2 &a = w.line[k], &b = w.line[k + 1];
            const double l = dist(a, b);
            for (; carry < l; carry += 4) {
                const Point2 c{a.x + (b.x - a.x) * carry / l, a.y + (b.y - a.y) * carry / l};
                if (std::any_of(stops.begin(), stops.end(), [&](const Point2& s) { return dist(s, c) < 3.4; })) continue;
                if (std::any_of(ways.begin(), ways.end(), [&](const Way& o) { return &o != &w && o.distance(c.x, c.y, 1.5) < 0; })) continue;
                bar(dashes, c, (b.x - a.x) / l, (b.y - a.y) / l, 2, 0.14);
            }
            carry -= l;
        }
    }
    LandMaterial paint{"", "", white, "", 1, {}};
    plate("raya", dashes, z += kLayer, 0.0002, paint, nullptr);
    if (!dashes.empty()) { out.back().joinOutline = true; out.back().inked = false; }
    plate("paso de cebra", zebra, z += kLayer, 0.0002, paint, nullptr);
    if (!zebra.empty()) { out.back().joinOutline = true; out.back().inked = false; }
    return out;
}
}  // namespace art
