#include "artcore/i18n.hpp"
#include "artcore/creature.hpp"
#include <algorithm>
#include <deque>
#include <mutex>
#include <stdexcept>
#include "artcore/project.hpp"
#include "field.hpp"
#include "surface.hpp"
namespace art {
namespace {
[[noreturn]] void bad(const std::string& s) { throw std::runtime_error("animal: " + s); }
double sat(double v) { return std::clamp(v, 0.0, 1.0); }
double step(double lo, double hi, double v) { const double t = sat((v - lo) / (hi - lo)); return t * t * (3 - 2 * t); }
Vec3 vec(const Json& j, const Vec3& def = {}) {
    if (j.isNull()) return def;
    const auto& a = j.items();
    if (a.size() != 3) bad(tr("se esperaban 3 números"));
    const Vec3 v{a[0].number(), a[1].number(), a[2].number()};
    if (!(length(v) < 1e4)) bad(tr("medida no válida"));
    return v;
}
Json put(const Vec3& v) { Json a = Json::array(); a.push(v.x); a.push(v.y); a.push(v.z); return a; }
Color mix(Color a, Color b, double t) {
    const auto f = [&](uint8_t p, uint8_t q) { return uint8_t(std::clamp(p + (q - p) * t + 0.5, 0.0, 255.0)); };
    return {f(a.r, b.r), f(a.g, b.g), f(a.b, b.b)};
}
Color bright(Color c, double k) { const auto f = [&](uint8_t v) { return uint8_t(std::clamp(v * k + 0.5, 0.0, 255.0)); }; return {f(c.r), f(c.g), f(c.b)}; }
double fbm(const Vec3& p, int n) { double s = 0, a = 0.5, f = 1; for (int i = 0; i < n; ++i) { s += a * noise3(p * f); a *= 0.5; f *= 2.07; } return s; }
Prim primOf(const SculptPart& q, bool flip) {
    const double sx = flip ? -1 : 1;
    const Vec3 at{q.pos.x * sx, q.pos.y, q.pos.z}, to{q.to.x * sx, q.to.y, q.to.z};
    const Mat4 m = Pose{Quat::euler(rad(q.euler.x), rad(q.euler.y) * sx, rad(q.euler.z) * sx), at}.matrix();
    Prim p = q.kind == 1 ? Prim::cone(at, to, q.dims.x, q.dims.y, q.soft, 0, q.step == 1)
           : q.kind == 2 ? Prim::box(m, q.dims, q.round * std::min({q.dims.x, q.dims.y, q.dims.z}), q.soft, 0, q.step == 1)
           : q.kind == 3 ? Prim::profile(m, q.dims.x, q.path, q.round, q.soft, 0, q.step == 1) : Prim::ellipsoid(m, q.dims, q.soft, 0, q.step == 1);
    p.late = q.step == 2;
    return p;
}
int boneOf(const Creature& c, const std::string& n) { for (size_t i = 0; i < c.bones.size(); ++i) if (c.bones[i].name == n) return int(i); return -1; }
std::string twin(std::string n) { if (n.size() > 4 && !n.compare(n.size() - 4, 4, "_izq")) n.replace(n.size() - 4, 4, "_der"); return n; }
}  // namespace

const std::vector<const char*>& coatNames() {
    static const std::vector<const char*> n = {"Liso", "Atigrado", "Manchas grandes", "Moteado", "Rayas anchas", "Plumas", "Escamas", "Caparazón"};
    return n;
}
std::string coatPart(const std::string& key) {
    static const std::map<std::string, std::string> n = {{"pelo", "Principal"}, {"dibujo", "Dibujo"}, {"vientre", "Vientre"}, {"crin", "Crin y cola"}, {"hocico", "Hocico"}, {"patas", "Patas"}, {"orejas", "Orejas por dentro"},
        {"cola", "Punta de la cola"}, {"cascos", "Cascos"}, {"pico", "Pico"}, {"alas", "Alas"}, {"pecho", "Pecho"}, {"cabeza", "Cabeza"}, {"caparazon", "Caparazón"}, {"mascara", "Máscara"}, {"boca", "Boca por dentro"}, {"cuernos", "Cuernos"}, {"garras", "Garras"}, {"lomo", "Lomo"}, {"cuello", "Cuello"}, {"membrana", "Membrana de las alas"}, {"puas", "Púas"}, {"cara", "Cara"}};
    const auto i = n.find(key);
    return i == n.end() ? key : i->second;
}
Creature Creature::fromJson(const Json& j) {
    Creature c;
    for (const Json& k : j["bones"].items()) {
        Bone b;
        b.name = k["name"].string();
        const std::string up = k.string("parent", "");
        b.parent = up.empty() ? -1 : boneOf(c, up);
        if (b.name.empty() || boneOf(c, b.name) >= 0 || (b.parent < 0 && (!up.empty() || !c.bones.empty()))) bad(tr("huesos mal ordenados: ") + b.name);
        b.at = vec(k["at"]); b.to = vec(k["to"]);
        if (length(b.to - b.at) < 1e-5) bad(tr("hueso sin longitud: ") + b.name);
        c.bones.push_back(std::move(b));
    }
    if (c.bones.empty() || c.bones.size() > 120) bad(tr("número de huesos no válido"));
    // Las partes usan la misma descripción que las esculturas, más el hueso y el color.
    c.cell = std::clamp(j.number("cell", 0.01), 0.0005, 10.0);
    Json bare = Json::object(), add = Json::array(), cut = Json::array(), over = Json::array();
    for (const Json& k : j["parts"].items()) { const std::string s = k.string("step", "add"); (s == "cut" ? cut : s == "over" ? over : add).push(k); }
    bare.set("cell", c.cell); bare.set("add", add); bare.set("cut", cut); bare.set("over", over);
    const Sculpt all = sculptFromJson(bare);
    size_t at = 0;
    for (const Json* list : {&add, &cut, &over})
        for (const Json& k : list->items()) {
            Part p;
            p.shape = all.parts.at(at++);
            p.bone = boneOf(c, k["bone"].string());
            if (p.bone < 0) bad(tr("hueso inexistente: ") + k["bone"].string());
            p.color = k.string("color", "");
            c.parts.push_back(std::move(p));
        }
    if (!j["tints"].isNull())
        for (const Json& k : j["tints"].items()) {
            Tint t{k["color"].string(), vec(k["pos"]), vec(k["dims"]), vec(k["euler"]), std::clamp(k.number("soft", 0.1), 0.001, 2.0), k.boolean("both", false)};
            if (!(t.dims.x > 0 && t.dims.y > 0 && t.dims.z > 0)) bad(tr("zona de color no válida"));
            c.tints.push_back(std::move(t));
        }
    if (!j["details"].isNull()) for (const Json& k : j["details"].items()) c.details.push_back({vec(k["at"]), vec(k["half"]), std::clamp(k.number("cell", c.cell), 0.0005, 10.0)});
    if (const Json& m = j["mouth"]; !m.isNull()) {
        c.mouth = {vec(m["at"]), vec(m["to"]), std::clamp(m.number("wide", 0), 0.0, 100.0), std::clamp(m.number("gap", 0.002), 1e-5, 1.0), std::clamp(m.number("open", 30), 0.0, 90.0)};
        if (length(c.mouth.to - c.mouth.at) < 1e-5 || boneOf(c, "mandibula") < 0 || boneOf(c, "cabeza") < 0) bad(tr("boca no válida"));
    }
    c.head = std::clamp(j.number("head", 1), 0.5, 2.5);
    c.flex = std::clamp(j.number("flex", 0.05), 1e-4, 10.0);
    c.fur = std::clamp(j.number("fur", 0.5), 0.0, 1.0);
    c.grain = std::clamp(j.number("grain", 1), 0.01, 100.0);
    c.shine = std::clamp(j.number("shine", 0.1), 0.0, 1.0);
    c.coat = int(std::clamp(j.number("coat", 0), 0.0, double(coatNames().size() - 1)));
    c.coatAmount = std::clamp(j.number("coatAmount", 0.5), 0.0, 1.0);
    c.coatSize = std::clamp(j.number("coatSize", 1), 0.2, 5.0);
    if (!j["painted"].isNull()) for (const auto& [n, v] : j["painted"].members()) c.painted[n] = v.string();
    if (!j["colors"].isNull()) for (const auto& [n, v] : j["colors"].members()) c.colors[n] = colorFromJson(v, {});
    const Json clean = c.toJson();
    c.shapeKey = clean["bones"].dump() + clean["parts"].dump() + clean["details"].dump() + Json(c.cell).dump() + "/" + Json(c.flex).dump() + clean["mouth"].dump();
    return c;
}
Json Creature::toJson() const {
    Json o = Json::object(), bs = Json::array(), ps = Json::array(), ts = Json::array(), ds = Json::array(), cs = Json::object();
    for (const Bone& b : bones) {
        Json k = Json::object();
        k.set("name", b.name);
        if (b.parent >= 0) k.set("parent", bones[size_t(b.parent)].name);
        k.set("at", put(b.at)); k.set("to", put(b.to));
        bs.push(std::move(k));
    }
    static constexpr const char *kinds[] = {"ellipsoid", "cone", "box", "profile"}, *steps[] = {"add", "cut", "over"};
    for (const Part& q : parts) {
        const SculptPart& p = q.shape;
        Json k = Json::object();
        k.set("bone", bones[size_t(q.bone)].name);
        if (p.step) k.set("step", steps[p.step]);
        if (p.kind) k.set("shape", kinds[p.kind]);
        k.set("pos", put(p.pos));
        if (p.kind == 1) k.set("to", put(p.to));
        if (p.path) { Json l = Json::array(); for (const Vec3& v : *p.path) { l.push(v.y); l.push(v.z); } k.set("path", std::move(l)); }
        if (p.euler.x != 0 || p.euler.y != 0 || p.euler.z != 0) k.set("euler", put(p.euler));
        k.set("dims", put(p.dims)); k.set("soft", p.soft);
        if (p.round > 0) k.set("round", p.round);
        if (p.both) k.set("both", true);
        if (!q.color.empty()) k.set("color", q.color);
        ps.push(std::move(k));
    }
    for (const Tint& t : tints) {
        Json k = Json::object();
        k.set("color", t.color); k.set("pos", put(t.pos)); k.set("dims", put(t.dims));
        if (t.euler.x != 0 || t.euler.y != 0 || t.euler.z != 0) k.set("euler", put(t.euler));
        k.set("soft", t.soft);
        if (t.both) k.set("both", true);
        ts.push(std::move(k));
    }
    for (const Detail& d : details) { Json k = Json::object(); k.set("at", put(d.at)); k.set("half", put(d.half)); k.set("cell", d.cell); ds.push(std::move(k)); }
    for (const auto& [n, v] : colors) cs.set(n, colorToJson(v));
    if (!painted.empty()) { Json k = Json::object(); for (const auto& [n, v] : painted) k.set(n, v); o.set("painted", std::move(k)); }
    if (mouth.wide > 0) { Json k = Json::object(); k.set("at", put(mouth.at)); k.set("to", put(mouth.to)); k.set("wide", mouth.wide); k.set("gap", mouth.gap); k.set("open", mouth.open); o.set("mouth", std::move(k)); }
    if (head != 1) o.set("head", head);
    o.set("cell", cell); o.set("flex", flex); o.set("fur", fur); o.set("grain", grain); o.set("shine", shine);
    o.set("coat", coat); o.set("coatAmount", coatAmount); o.set("coatSize", coatSize);
    o.set("colors", std::move(cs)); o.set("bones", std::move(bs)); o.set("parts", std::move(ps)); o.set("tints", std::move(ts)); o.set("details", std::move(ds));
    return o;
}
bool ofHead(const Creature& c, const std::string& bone) {
    for (int b = boneOf(c, bone); b >= 0; b = c.bones[size_t(b)].parent) if (c.bones[size_t(b)].name == "cabeza") return true;
    return false;
}
Creature grownHead(const Creature& c) {
    const int neck = boneOf(c, "cabeza");
    if (c.head == 1 || neck < 0) return c;
    Creature o = c;
    const double k = c.head;
    const Vec3 j = c.bones[size_t(neck)].at;
    const auto move = [&](Vec3& p) { p = j + (p - j) * k; };
    for (Creature::Bone& b : o.bones) if (ofHead(c, b.name)) { move(b.at); move(b.to); }
    for (Creature::Part& p : o.parts) {
        if (!ofHead(c, c.bones[size_t(p.bone)].name)) continue;
        move(p.shape.pos); move(p.shape.to);
        p.shape.dims = p.shape.dims * k; p.shape.soft *= k; p.shape.round *= p.shape.kind == 3 ? k : 1;
        if (p.shape.path) { std::vector<Vec3> l = *p.shape.path; for (Vec3& v : l) v = v * k; p.shape.path = std::make_shared<const std::vector<Vec3>>(std::move(l)); }
    }
    if (!c.details.empty()) {                    // la primera zona fina es la cabeza
        const Creature::Detail& d = c.details[0];
        for (Creature::Tint& t : o.tints) if (std::fabs(t.pos.y - d.at.y) < d.half.y && std::fabs(t.pos.z - d.at.z) < d.half.z) { move(t.pos); t.dims = t.dims * k; }
        move(o.details[0].at);
        o.details[0].half = d.half * k;
    }
    move(o.mouth.at); move(o.mouth.to); o.mouth.wide *= k; o.mouth.gap *= k;
    o.head = 1;
    o.shapeKey += "h" + Json(k).dump();
    return o;
}
void setCreature(Scene& s, Id root, const Creature& c) {
    Node* r = s.find(root);
    if (!r) return;
    const double was = r->creature ? r->creature->head : 1, grow = r->size;
    r->creature = std::make_shared<const Creature>(c);
    if (was != c.head) {
        // Los huesos de la cabeza se separan más y las piezas sujetas a ella crecen.
        const std::vector<Node> bones = creatureSkeleton(c);
        for (const Node& b : bones) if (const Id id = s.findPart(b.name, root)) s.find(id)->local.pos = b.name == bones[0].name ? s.find(id)->local.pos : b.local.pos * grow;
        const double k = c.head / was;
        std::vector<Id> pieces;
        for (const Node& n : s.nodes()) {
            if (n.shape.type == ShapeType::None || s.unitOf(n.id) != root) continue;
            const Node* up = s.find(n.parent);
            if (up && ofHead(c, up->name)) pieces.push_back(n.id);
        }
        for (const Id id : pieces) { Node& n = *s.find(id); n.local.pos = n.local.pos * k; scaleShape(n, k); }
    }
    for (const auto& [name, key] : c.painted) if (const Id id = s.findPart(name, root)) s.find(id)->color = c.color(key);
}
Mat4 boneRest(const Creature::Bone& b) {
    // Primero alrededor de X, en el plano del animal; después, lo que se abra hacia los lados.
    const Vec3 d = normalized(b.to - b.at);
    const double flat = std::sqrt(d.y * d.y + d.z * d.z);
    const double a = flat > 1e-6 ? det::atan2(-d.y, d.z) : 0;
    return Pose{Quat::axisAngle({1, 0, 0}, a) * Quat::axisAngle({0, 1, 0}, det::atan2(d.x, flat)), b.at}.matrix();
}
std::vector<Node> creatureSkeleton(const Creature& given) {
    const Creature c = grownHead(given);
    std::vector<Node> out;
    for (const Creature::Bone& b : c.bones) {
        Node n;
        n.name = b.name;
        n.parent = Id(b.parent + 1);
        const Mat4 m = boneRest(b);
        n.local = Pose::fromMatrix(b.parent < 0 ? m : boneRest(c.bones[size_t(b.parent)]).rigidInverse() * m);
        out.push_back(std::move(n));
    }
    return out;
}
namespace {
// Ranura de la boca: una caja fina de la comisura a la punta.
Prim slitOf(const Creature::Mouth& m) {
    const Vec3 d = m.to - m.at;
    const double l = length(d);
    const Mat4 at = Pose{Quat::axisAngle({1, 0, 0}, det::atan2(-d.z, -d.y)), m.at + d * 0.56}.matrix();
    return Prim::box(at, {m.wide, l * 0.56, m.gap}, m.gap * 0.6, m.gap * 0.5, 0, true);
}
Skin build(const Creature& c, double rough) {
    Skin s;
    for (const Creature::Bone& b : c.bones) { Skin::Bone k; k.name = b.name; k.bind = boneRest(b); k.inverse = k.bind.rigidInverse(); k.length = length(b.to - b.at); s.bones.push_back(std::move(k)); }
    Field f;
    Vec3 lo{1e9, 1e9, 1e9}, hi{-1e9, -1e9, -1e9};
    const auto grow = [&](const Vec3& p, double r) { lo = {std::min(lo.x, p.x - r), std::min(lo.y, p.y - r), std::min(lo.z, p.z - r)}; hi = {std::max(hi.x, p.x + r), std::max(hi.y, p.y + r), std::max(hi.z, p.z + r)}; };
    for (const Creature::Part& q : c.parts)
        for (int k = 0; k < (q.shape.both ? 2 : 1); ++k) {
            Prim p = primOf(q.shape, k == 1);
            const int other = k ? boneOf(c, twin(c.bones[size_t(q.bone)].name)) : q.bone;
            p.bone = other < 0 ? q.bone : other;
            if (!p.cut) {
                const double pad = p.soft * 0.5 + 2.5 * c.cell * rough;
                if (p.kind == Prim::Kind::Cone) { grow(p.a, p.r1 + pad); grow(p.a + p.ba, p.r2 + pad); }
                else {
                    const Mat4 m = p.inv.rigidInverse();
                    if (p.kind == Prim::Kind::Profile) { for (const Vec3& v : *p.outline) for (const double e : {-p.dims.x, p.dims.x}) grow(m.point({e, v.y, v.z}), pad); }
                    else for (int e = 0; e < 8; ++e) grow(m.point({e & 1 ? p.dims.x : -p.dims.x, e & 2 ? p.dims.y : -p.dims.y, e & 4 ? p.dims.z : -p.dims.z}), pad);
                }
            }
            f.add(p);
        }
    const Creature::Mouth& mo = c.mouth;
    if (mo.wide > 0) f.add(slitOf(mo));
    f.finish();
    if (hi.x < lo.x) bad(tr("sin volumen"));
    std::vector<Chunk> fine;
    for (const Creature::Detail& d : c.details) fine.push_back({Mat4{}, d.at - d.half, d.at + d.half, d.cell * rough});
    const Vec3 size = hi - lo;
    const double cell = std::max(c.cell * rough, std::cbrt(size.x * size.y * size.z / 8e6));
    const FieldView view(f);
    netSurface(view, Chunk{Mat4{}, lo, hi, cell}, [&](const Vec3& p) { for (const Chunk& k : fine) if (k.contains(p, cell * 1.8)) return true; return false; }, s.pos, s.nrm, s.idx);
    for (const Chunk& k : fine) netSurface(view, k, nullptr, s.pos, s.nrm, s.idx);
    for (Vec3& n : s.nrm) if (dot(n, n) < 0.5) n = {0, 0, 1};
    std::vector<double> best(c.bones.size());
    const int jaw = mo.wide > 0 ? boneOf(c, "mandibula") : -1, skull = boneOf(c, "cabeza");
    const Vec3 along = mo.to - mo.at;
    const double ml = std::max(length(along), 1e-9);
    const Vec3 fwd = along * (1 / ml), up{0, fwd.z, -fwd.y};     // de la comisura a la punta, y hacia arriba
    for (const Vec3& p : s.pos) {
        std::fill(best.begin(), best.end(), 1e9);
        f.perBone(p, best);
        if (jaw >= 0) {                                          // debajo de la ranura manda la mandíbula
            best[size_t(skull)] = std::min(best[size_t(skull)], best[size_t(jaw)]);
            best[size_t(jaw)] = 1e9;
        }
        const double least = *std::min_element(best.begin(), best.end());
        struct W { double w; size_t b; };
        W top[4] = {{0, 0}, {0, 0}, {0, 0}, {0, 0}};
        for (size_t b = 0; b < best.size(); ++b) {
            double w = sat(1 - (best[b] - least) / std::min(c.flex, s.bones[b].length * 0.6 + c.flex * 0.15));
            w *= w;
            for (int k = 0; w > 0 && k < 4; ++k) if (w > top[k].w) { for (int q = 3; q > k; --q) top[q] = top[q - 1]; top[k] = {w, b}; break; }
        }
        if (jaw >= 0) {
            const Vec3 q = p - mo.at;
            const double t = dot(q, fwd) / ml;
            if (dot(q, up) < 0 && t > 0) {
                const double k = step(0, 0.35, t);
                size_t last = 3;
                for (size_t i = 0; i < 4; ++i)
                    if (top[i].b == size_t(skull) && top[i].w > 0) {
                        if (top[last].w <= top[i].w * k) top[last] = {top[i].w * k, size_t(jaw)};
                        top[i].w *= 1 - k;
                        break;
                    }
                std::stable_sort(top, top + 4, [](const W& a, const W& b) { return a.w > b.w; });
            }
        }
        const double sum = std::max(top[0].w + top[1].w + top[2].w + top[3].w, 1e-12);
        std::array<uint8_t, 4> id{};
        std::array<float, 4> w{};
        for (size_t k = 0; k < 4; ++k) { id[k] = uint8_t(top[k].b); w[k] = float(top[k].w / sum); }
        s.bone.push_back(id);
        s.weight.push_back(w);
        s.jaw.push_back(0.f);
    }
    for (size_t t = 0; t < s.idx.size(); t += 3) {
        double w[3];
        for (size_t k = 0; k < 3; ++k) w[k] = double(s.weight[s.idx[t + k]][0]);
        const size_t k = w[0] >= w[1] && w[0] >= w[2] ? 0 : w[1] >= w[2] ? 1 : 2;
        s.owner.push_back(s.bone[s.idx[t + k]][0]);
    }
    s.layers.push_back({0, s.idx.size() / 3, -1, -1});
    s.skinVertices = s.pos.size();
    return s;
}
}  // namespace
std::shared_ptr<const Skin> creatureSkin(const Creature& c, int coarse) {
    static std::mutex lock;
    static std::deque<std::pair<std::string, std::shared_ptr<const Skin>>> memory;
    std::string key = c.shapeKey + (c.head != 1 ? "h" + Json(c.head).dump() : "") + "x";
    {
        const std::lock_guard<std::mutex> hold(lock);
        for (const int level : {std::max(coarse, 1), 2}) {
            for (const auto& m : memory) if (m.first == key + std::to_string(level)) return m.second;
            if (coarse) break;
        }
        if (!coarse) coarse = 2;
        key += std::to_string(coarse);
    }
    auto made = std::make_shared<const Skin>(build(grownHead(c), coarse));
    const std::lock_guard<std::mutex> hold(lock);
    memory.push_back({key, made});
    if (memory.size() > 24) memory.pop_front();
    return made;
}

// Pelaje, listo para consultar punto a punto.
std::shared_ptr<const Hide> compileHide(const Creature& given, double jaw) {
    const Creature c = grownHead(given);
    auto h = std::make_shared<Hide>();
    h->fur = c.fur; h->grain = c.grain; h->coat = c.coat; h->amount = c.coatAmount; h->scale = c.coatSize;
    h->base = c.color("pelo"); h->mark = c.colors.count("dibujo") ? c.color("dibujo") : bright(c.color("pelo"), 0.5);
    h->edge = c.cell * 0.6;
    for (const Creature::Tint& t : c.tints)
        for (int k = 0; k < (t.both ? 2 : 1); ++k) {
            const double sx = k ? -1 : 1;
            h->zones.push_back({Pose{Quat::euler(rad(t.euler.x), rad(t.euler.y) * sx, rad(t.euler.z) * sx), {t.pos.x * sx, t.pos.y, t.pos.z}}.matrix().rigidInverse(), t.dims, t.soft, c.color(t.color)});
        }
    for (const Creature::Part& p : c.parts)
        if (p.shape.step != 1)
            for (int k = 0; k < (p.shape.both ? 2 : 1); ++k) {
                if (p.color.empty()) h->rest.push_back(primOf(p.shape, k == 1));
                else h->own.push_back({primOf(p.shape, k == 1), c.color(p.color), p.color == "caparazon", p.color == "cuernos" || p.color == "garras" || p.color == "puas" || p.color == "pico" || p.color == "cascos"});
            }
    if (h->own.empty()) h->rest.clear();
    if (c.mouth.wide > 0) { h->mouth.push_back(slitOf(c.mouth)); h->inside = c.colors.count("boca") ? c.color("boca") : Color{122, 42, 46}; h->inside = mix(bright(h->inside, 0.28), h->inside, sat(jaw)); h->lip = h->edge * (0.10 + 0.25 * sat(jaw)); }
    return h;
}
void paintHide(const Hide& h, const Vec3& at, const Vec3& n, double pixel, bool fine, Surface& m) {
    const Vec3 p = at;                                          // postura de reposo, sin aumento
    const double g = h.grain;                                              // 1: un caballo; más, animales pequeños
    const auto edge = [&](double lo, double hi, double v) { return fine ? step(lo, hi, v) : v > (lo + hi) / 2 ? 1.0 : 0.0; };
    Color c = h.base;
    double shade = 1;
    int coat = h.coat;
    bool own = false, hard = false;                                         // hard: cuerno, uña; sin pelo ni escamas
    const Hide::Own* best = nullptr;
    double least = 1e9;
    for (const Hide::Own& o : h.own) if (const double d = o.prim.dist(p); d < least) { least = d; best = &o; }
    if (best && least < h.edge + best->prim.soft) {
        bool mine = true;
        for (const Prim& q : h.rest) if (q.dist(p) < least) { mine = false; break; }
        if (mine) { c = best->color; own = true; hard = best->hard; if (best->shell) coat = 7; else if (coat < 5 || hard) coat = 0; }
    }
    const Vec3 q{std::fabs(p.x), p.y, p.z};
    const double w = fbm(p * (3.0 * g), 2), s = h.scale / g, k = h.amount;
    double mark = 0;
    switch (coat) {
        case 1: mark = edge(0.55 - 0.5 * k, 0.80 - 0.5 * k, det::sin((p.y + 0.10 * w * s + 0.25 * q.x) * 34 / s) * (0.75 + 0.5 * noise3(p * (9 / s)))); break;
        case 2: mark = edge(-0.03, 0.03, fbm(p * (2.4 / s), 3) - 0.35 + 0.65 * k); break;
        case 3: {
            const double cell = 0.115 * s;
            const Vec3 u = p * (1 / cell), f{std::floor(u.x), std::floor(u.y), std::floor(u.z)};
            for (int i = 0; i < 27; ++i) {
                const Vec3 o{f.x + i % 3 - 1, f.y + (i / 3) % 3 - 1, f.z + i / 9 - 1};
                const Vec3 r{0.5 + 0.35 * noise3(o * 1.37), 0.5 + 0.35 * noise3(o * 1.37 + Vec3{9, 0, 0}), 0.5 + 0.35 * noise3(o * 1.37 + Vec3{0, 9, 0})};
                const Vec3 d = u - o - r;
                const double e = length(d);
                mark = std::max(mark, 1 - edge(0.26 + 0.26 * k, 0.33 + 0.26 * k, e));
            }
            break;
        }
        case 4: mark = edge(0.35 - 0.7 * k, 0.50 - 0.7 * k, det::sin((p.y * 0.9 + 0.35 * p.z + 0.12 * w * s) * 21 / s)); break;
        default: break;
    }
    if (!own || coat == 7) c = mix(c, h.mark, mark);
    if (!own)
        for (const Hide::Zone& z : h.zones) {
            const Vec3 v = z.inverse.point(p);
            const double d = length({v.x / z.dims.x, v.y / z.dims.y, v.z / z.dims.z}) + 0.10 * w;
            c = mix(c, z.color, 1 - edge(1 - z.soft, 1 + z.soft, d));
        }
    if (coat == 5 || coat == 6) {                                          // plumas o escamas: hileras montadas
        const double cell = (coat == 5 ? 0.045 : 0.03) * s, row = std::floor(p.y / cell), side = (std::fabs(n.z) > 0.6 ? p.x : p.z) / cell + 0.5 * (row - 2 * std::floor(row / 2));
        const double a = side - std::floor(side) - 0.5, b = p.y / cell - row, curve = b - 0.35 + 1.6 * a * a, fade = sat(1.8 - pixel / (cell * 0.35));
        shade *= 1 + (fine ? 0.22 : 0.12) * k * fade * (curve > 0.35 && curve < 0.52 ? -1.0 : 0.4 * (curve - 0.4));
    } else if (coat == 7) {                                                // placas hexagonales del caparazón
        const double cell = 0.085 * s, x = p.x / cell, y = p.y / cell * 1.1547;
        double d1 = 9, d2 = 9;
        for (int j = -1; j <= 1; ++j) for (int i = -1; i <= 1; ++i) {
            const double r = std::floor(y) + j, o = std::floor(x) + i + 0.5 * (r - 2 * std::floor(r / 2)), dx = x - o - 0.25, dy = (y - r - 0.5) * 0.866, d = std::sqrt(dx * dx + dy * dy);
            if (d < d1) { d2 = d1; d1 = d; } else d2 = std::min(d2, d);
        }
        const double gap = d2 - d1, line = 1 - edge(0.06, 0.13, gap);
        c = mix(c, h.mark, std::max(line, fine ? 0.35 * k * sat(1 - gap * 1.6) : 0.0));
        if (fine) shade *= 1 + 0.10 * det::sin(gap * 40) * sat(1.5 - pixel / (cell * 0.05));
    }
    if (fine && h.fur > 0 && coat < 5 && !hard) {                                   // mechones a lo largo del cuerpo
        const double f1 = sat(1.7 - pixel * g / 0.012), f2 = sat(1.7 - pixel * g / 0.030);
        shade *= 1 + h.fur * (0.30 * f1 * noise3({p.x * 95 * g, p.y * 22 * g, p.z * 70 * g}) + 0.22 * f2 * noise3({p.x * 34 * g, p.y * 9 * g, p.z * 26 * g}));
    }
    for (const Prim& gap : h.mouth) if (gap.dist(p) < h.lip) { c = h.inside; shade = 1; }
    m.color = bright(c, shade);
}
}  // namespace art
