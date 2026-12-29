#include "artcore/i18n.hpp"
#include "artcore/rig.hpp"
#include "artcore/body.hpp"
#include "artcore/creature.hpp"
#include <algorithm>
#include <stdexcept>
namespace art {
namespace {
[[noreturn]] void bad(const std::string& s) { throw std::runtime_error("esqueleto: " + s); }
Vec3 vec(const Json& j) {
    const auto& a = j.items();
    if (a.size() != 3) bad(tr("se esperaban 3 números"));
    return {a[0].number(), a[1].number(), a[2].number()};
}
void range(const Json& j, double& lo, double& hi) {
    if (j.isNull()) return;
    const auto& a = j.items();
    if (a.size() != 2 || !(a[0].number() <= a[1].number())) bad(tr("un límite necesita dos números en orden"));
    lo = rad(a[0].number()); hi = rad(a[1].number());
}
double angleOf(double sine, double cosine) { return det::atan2(sine, cosine); }
struct SwingTwist { Vec3 dir; double twist; };  // dirección del hueso y torsión
SwingTwist split(const Quat& r) {
    const double n = std::sqrt(r.w * r.w + r.z * r.z);
    double t = n > 1e-9 ? 2 * angleOf(r.z, r.w) : 0;
    if (t > kPi) t -= 2 * kPi;
    if (t < -kPi) t += 2 * kPi;
    return {r.rotate({0, 0, 1}), t};
}
Quat join(const Vec3& d, double twist) {
    const double side = std::sqrt(d.x * d.x + d.y * d.y);
    const Vec3 axis = side > 1e-9 ? Vec3{-d.y / side, d.x / side, 0} : Vec3{1, 0, 0};
    return Quat::axisAngle(axis, angleOf(side, d.z)) * Quat::axisAngle({0, 0, 1}, twist);
}
Id part(const Scene& s, Id root, const std::string& n) { return s.findPart(n, root); }
// Las mueve la expresión, no la pose.
bool facial(const std::string& n) { for (const char* k : {"boca", "ceja", "mandibula", "parpado"}) if (!n.rfind(k, 0)) return true; return false; }
Quat jointRotation(const Json& j) {
    if (!j["rot"].isNull()) {
        const auto& a = j["rot"].items();
        if (a.size() != 4) bad(tr("un cuaternión necesita 4 números"));
        const Quat q{a[0].number(), a[1].number(), a[2].number(), a[3].number()};
        if (!(q.norm2() > 1e-6 && q.norm2() < 1e6)) bad(tr("cuaternión no válido"));
        return q.normalized();
    }
    if (!j["swing"].isNull()) {  // [x, y] en grados y torsión aparte
        const auto& a = j["swing"].items();
        if (a.size() != 2) bad(tr("swing necesita dos ángulos"));
        return Quat::axisAngle({0, 1, 0}, rad(a[1].number())) * Quat::axisAngle({1, 0, 0}, rad(a[0].number())) *
               Quat::axisAngle({0, 0, 1}, rad(j.number("twist", 0)));
    }
    const Vec3 e = j["euler"].isNull() ? Vec3{} : vec(j["euler"]);
    return Quat::euler(rad(e.x), rad(e.y), rad(e.z));
}
}  // namespace

Quat Joint::clamp(const Quat& local) const {
    if (type == Type::Free) return local;
    const Quat r = (rest.conj() * local).normalized();
    SwingTwist s = split(r);
    const double twist = std::clamp(s.twist, twist0, twist1);
    if (type == Type::Hinge) {
        double a = angleOf(-s.dir.y, s.dir.z);
        // Fuera del recorrido se elige el tope más cercano girando por el camino corto.
        if (a < x0 || a > x1) {
            const auto away = [](double p, double q) { const double d = std::fabs(p - q); return std::min(d, 2 * kPi - d); };
            a = away(a, x0) < away(a, x1) ? x0 : x1;
        }
        const Quat fixed = Quat::axisAngle({1, 0, 0}, a) * Quat::axisAngle({0, 0, 1}, twist);
        return (rest * fixed).normalized();
    }
    const double side = std::sqrt(s.dir.x * s.dir.x + s.dir.y * s.dir.y), angle = angleOf(side, s.dir.z);
    if (side > 1e-9) {
        const double cx = s.dir.x / side, cy = s.dir.y / side;
        const double ax = std::max(cx < 0 ? -x0 : x1, 1e-6), ay = std::max(cy < 0 ? -y0 : y1, 1e-6);
        const double most = 1 / std::sqrt(cx * cx / (ax * ax) + cy * cy / (ay * ay));  // elipse por cuadrantes
        if (angle > most) {
            const auto [sn, cs] = det::sincos(most);
            s.dir = {cx * sn, cy * sn, cs};
        }
    }
    return (rest * join(s.dir, twist)).normalized();
}
Rig Rig::fromJson(const Json& j) {
    Rig r;
    r.name = j.string("name", "");
    for (const Json& k : j["joints"].items()) {
        Joint q;
        if (!k["rest"].isNull()) {  // euler en grados o cuaternión
            Json turn = Json::object();
            turn.set(k["rest"].items().size() == 4 ? "rot" : "euler", k["rest"]);
            q.rest = jointRotation(turn);
        }
        const std::string t = k.string("type", "free");
        if (t == "ball") q.type = Joint::Type::Ball;
        else if (t == "hinge") q.type = Joint::Type::Hinge;
        else if (t != "free") bad(tr("tipo de articulación desconocido: ") + t);
        range(k["x"], q.x0, q.x1); range(k["y"], q.y0, q.y1); range(k["twist"], q.twist0, q.twist1);
        r.joints[k["joint"].string()] = q;
    }
    if (!j["chains"].isNull())
        for (const Json& k : j["chains"].items()) {
            const auto& a = k.items();
            if (a.size() != 3) bad(tr("una cadena necesita 3 piezas"));
            r.chains.push_back({a[0].string(), a[1].string(), a[2].string()});
        }
    r.hips = j.string("hips", "");
    if (!j["swaps"].isNull()) for (const auto& [n, v] : j["swaps"].members()) r.swaps[n] = v.boolean();
    if (!j["pinned"].isNull()) for (const Json& k : j["pinned"].items()) r.pinned.push_back(k.string());
    return r;
}
const Chain* Rig::chainOf(const std::string& end) const {
    for (const Chain& c : chains) if (c.end == end) return &c;
    return nullptr;
}
const Rig* rigOf(const Scene& s, Id root, const RigBook& rigs) {
    const Node* n = s.find(root);
    if (!n || !n->jointed) return nullptr;
    const auto it = rigs.find(n->rig);
    if (it != rigs.end()) return &it->second;
    if (!n->rig.empty()) return nullptr;
    for (const auto& r : rigs) {
        bool all = !r.second.chains.empty() || !r.second.hips.empty();
        for (const Chain& c : r.second.chains) all &= part(s, root, c.end) && part(s, root, c.lower) && part(s, root, c.upper);
        if (all && (r.second.hips.empty() || part(s, root, r.second.hips))) return &r.second;
    }
    return nullptr;
}
bool limitJoint(Scene& s, Id id, const Rig& rig) {
    Node* n = s.find(id);
    const Joint* j = n ? rig.joint(n->name) : nullptr;
    if (!j) return false;
    const Quat q = j->clamp(n->local.rot), old = n->local.rot;
    const double same = std::fabs(q.w * old.w + q.x * old.x + q.y * old.y + q.z * old.z);
    if (same > 1 - 1e-9) return false;
    n->local.rot = q;
    return true;
}
// Si el brazo ha quedado dentro del pecho, gira el codo alrededor de la recta del hombro a la mano hasta sacarlo.
static void clearChest(Scene& s, Id root, const Rig& rig, Id up, Id low, Id end, const Vec3& target, bool limits) {
    const Id hip = part(s, root, "cadera"), neck = part(s, root, "cuello"), l = part(s, root, "brazo_izq"), r = part(s, root, "brazo_der");
    if (!hip || !neck || !l || !r || (up != l && up != r)) return;
    const Vec3 base = s.worldMatrix(hip).translation(), axis = s.worldMatrix(neck).translation() - base, pl = s.worldMatrix(l).translation(), pr = s.worldMatrix(r).translation();
    const double half = 0.5 * length(pl - pr), tall = dot(axis, axis);
    if (half < 1e-6 || tall < 1e-9) return;
    const Vec3 side = normalized(pl - pr), depth = normalized(cross(axis, side));
    // Cuánto entra en el tronco, visto como un cilindro ovalado que incluye el grosor del brazo.
    const auto inside = [&] {
        const Vec3 a = s.worldMatrix(up).translation(), b = s.worldMatrix(low).translation(), c = s.worldMatrix(end).translation();
        double sum = 0;
        for (int i = 0; i < 6; ++i) {
            const Vec3 p = i < 3 ? a + (b - a) * (0.55 + 0.225 * i) : b + (c - b) * (0.25 * (i - 2)), d = p - base;
            const double t = dot(d, axis) / tall;
            if (t < -0.05 || t > 0.98) continue;
            const double x = dot(d, side) / (0.86 * half), y = dot(d, depth) / (0.74 * half);
            sum += std::max(0.0, 1 - std::sqrt(x * x + y * y));
        }
        return sum;
    };
    if (inside() < 0.05) return;
    const Quat was = s.find(up)->local.rot;
    const Vec3 from = s.worldMatrix(up).translation(), to = s.worldMatrix(end).translation(), line = to - from;
    if (length(line) < 1e-6) return;
    const double miss0 = length(to - target);
    Quat best = was;
    double least = inside();
    for (int i = 1; i <= 17; ++i) for (const int g : {1, -1}) {
        s.find(up)->local.rot = was;
        s.rotateWorld(up, line * (1 / length(line)), rad(g * 10.0 * i));
        if (limits) limitJoint(s, up, rig);
        const double miss = length(s.worldMatrix(end).translation() - target) - miss0;
        if (miss > 0.02 * half) continue;
        const double cost = inside() + 0.012 * i;                  // cuanto menos gire, mejor
        if (cost < least - 1e-9) { least = cost; best = s.find(up)->local.rot; }
    }
    s.find(up)->local.rot = best;
}
void reach(Scene& s, Id root, const Rig& rig, const Chain& c, const Vec3& target, bool limits) {
    const Id up = part(s, root, c.upper), low = part(s, root, c.lower), end = part(s, root, c.end);
    if (!up || !low || !end) return;
    const Joint* hinge = rig.joint(c.lower);
    const Quat rest = hinge ? hinge->rest : Quat{};
    double lo = 0, hi = rad(150);
    if (hinge && hinge->type == Joint::Type::Hinge) { lo = hinge->x0; hi = hinge->x1; }
    // "a" es la posición más estirada y "b" la más doblada.
    const double a = std::fabs(lo) < std::fabs(hi) ? lo : hi, b = a == lo ? hi : lo;
    for (int pass = 0; pass < (limits ? 6 : 2); ++pass) {
        const Vec3 origin = s.worldMatrix(up).translation();
        const double want = length(target - origin);
        Node* l = s.find(low);
        const Vec3 p = s.find(end)->local.pos;
        const double twist = split((rest.conj() * l->local.rot).normalized()).twist;
        const auto bent = [&](double x) { return (rest * Quat::axisAngle({1, 0, 0}, x) * Quat::axisAngle({0, 0, 1}, twist)).normalized(); };
        double t0 = 0, t1 = 1;  // la distancia decrece al doblar: bisección
        for (int i = 0; i < 50; ++i) {
            const double t = (t0 + t1) / 2;
            if (length(l->local.pos + bent(a + (b - a) * t).rotate(p)) > want) t0 = t; else t1 = t;
        }
        l->local.rot = bent(a + (b - a) * (t0 + t1) / 2);
        const Vec3 from = normalized(s.worldMatrix(end).translation() - origin), to = normalized(target - origin);
        const Vec3 axis = cross(from, to);
        const double sine = length(axis);
        if (want > 1e-6 && sine > 1e-9) s.rotateWorld(up, axis * (1 / sine), angleOf(sine, dot(from, to)));
        if (limits) limitJoint(s, up, rig);
    }
    clearChest(s, root, rig, up, low, end, target, limits);
}
void moveHips(Scene& s, Id root, const Rig& rig, const Vec3& delta, bool limits) {
    const Id hips = part(s, root, rig.hips);
    if (!hips) return;
    std::vector<std::pair<const Chain*, Vec3>> hold;
    std::vector<std::pair<Id, Quat>> flat;  // los pies conservan su orientación
    for (const std::string& n : rig.pinned)
        if (const Chain* c = rig.chainOf(n))
            if (const Id e = part(s, root, n)) {
                hold.push_back({c, s.worldMatrix(e).translation()});
                flat.push_back({e, Quat::fromMatrix(s.worldMatrix(e))});
            }
    Node* n = s.find(hips);
    n->local.pos = n->local.pos + (n->parent ? s.worldMatrix(n->parent).rigidInverse().rotate(delta) : delta);
    for (const auto& h : hold) reach(s, root, rig, *h.first, h.second, limits);
    for (const auto& f : flat) {
        Node* e = s.find(f.first);
        e->local.rot = (Quat::fromMatrix(s.worldMatrix(e->parent)).conj() * f.second).normalized();
        if (limits) limitJoint(s, f.first, rig);
    }
}
void applyPose(Scene& s, Id root, const Rig& rig, const Json& pose) {
    if (!s.find(root)) return;
    // Se valida todo antes de tocar nada.
    std::vector<std::pair<Id, Quat>> turns;
    for (const Json& k : pose["joints"].items()) {
        const std::string& n = k["joint"].string();
        const Quat q = jointRotation(k);
        if (const Joint* j = rig.joint(n)) if (const Id id = part(s, root, n)) turns.push_back({id, (j->rest * q).normalized()});
    }
    for (const auto& j : rig.joints) if (const Id id = part(s, root, j.first)) if (!facial(j.first)) s.find(id)->local.rot = j.second.rest;
    for (const auto& [n, v] : rig.swaps) if (const Id id = part(s, root, n)) s.find(id)->visible = pose["swaps"].isNull() ? v : pose["swaps"].boolean(n.c_str(), v);
    for (const auto& t : turns) s.find(t.first)->local.rot = t.second;
    if (const Node* r = s.find(root); r->body) spreadArms(s, root, 0, armSpread(*r->body));
    // Apoya la pieza más baja en el suelo del conjunto; "lift" la separa (saltos).
    const std::string& body = rig.hips;
    Vec3 lo, hi;
    const Id hips = part(s, root, body);
    if (!hips || !s.bounds(root, lo, hi, true)) return;
    const double size = std::max(hi.z - lo.z, 0.01), ground = s.worldMatrix(root).translation().z;
    const double dz = ground - lo.z + pose.number("lift", 0) * size;
    Node* n = s.find(hips);
    n->local.pos = n->local.pos + s.worldMatrix(n->parent).rigidInverse().rotate({0, 0, dz});
}
Json poseToJson(const Scene& s, Id root, const Rig& rig, const std::string& name, const std::string& rigName) {
    Json o = Json::object(), js = Json::array();
    for (const auto& j : rig.joints) {
        const Id id = part(s, root, j.first);
        if (!id || facial(j.first)) continue;
        const Quat q = (j.second.rest.conj() * s.find(id)->local.rot).normalized();
        if (std::fabs(q.w) > 1 - 1e-12) continue;
        Json k = Json::object(), r = Json::array();
        k.set("joint", j.first);
        for (const double v : {q.w, q.x, q.y, q.z}) r.push(v);
        k.set("rot", std::move(r));
        js.push(std::move(k));
    }
    o.set("name", name);
    o.set("rig", rigName);
    if (!rig.swaps.empty()) {
        Json w = Json::object();
        for (const auto& [n, v] : rig.swaps) if (const Id id = part(s, root, n)) w.set(n, s.find(id)->visible);
        o.set("swaps", std::move(w));
    }
    o.set("joints", std::move(js));
    return o;
}
void applyHand(Scene& s, Id root, const Rig& rig, const Json& hand, const std::string& side) {
    for (const auto& j : rig.joints)  // dedos: nombre + 1 o 2 + lado
        if (const size_t n = j.first.size(); n > 5 && !j.first.compare(n - 4, 4, "_" + side) && (j.first[n - 5] == '1' || (j.first[n - 5] == '2' && j.first.rfind("boca", 0))))
            if (const Id id = part(s, root, j.first)) s.find(id)->local.rot = j.second.rest;
    for (const Json& k : hand["joints"].items()) {
        const std::string n = k["joint"].string() + "_" + side;
        const Joint* j = rig.joint(n);
        const Id id = part(s, root, n);
        if (!j || !id) continue;
        Quat q = jointRotation(k);
        if (side == "der") q = {q.w, q.x, -q.y, -q.z};
        s.find(id)->local.rot = (j->rest * q).normalized();
    }
}
void mirrorPose(Scene& s, Id root, const Rig& rig) {
    const auto other = [](std::string n) {
        const size_t k = n.size();
        if (k > 4 && !n.compare(k - 4, 4, "_izq")) n.replace(k - 4, 4, "_der");
        else if (k > 4 && !n.compare(k - 4, 4, "_der")) n.replace(k - 4, 4, "_izq");
        return n;
    };
    std::map<Id, Quat> next;
    for (const auto& j : rig.joints) {
        const std::string twin = other(j.first);
        const Joint* t = rig.joint(twin);
        const Id from = part(s, root, j.first), to = part(s, root, twin);
        if (!t || !from || !to) continue;
        const Quat r = j.second.rest.conj() * s.find(from)->local.rot;
        next[to] = (t->rest * Quat{r.w, r.x, -r.y, -r.z}).normalized();  // reflexión en el plano X = 0
    }
    for (const auto& n : next) s.find(n.first)->local.rot = n.second;
}
void applyGesture(Scene& s, Id root, const Rig& rig, const Json& g) {
    const Node* r = s.find(root);
    if (!r) return;
    const double open = r->creature && r->creature->mouth.wide > 0 ? r->creature->mouth.open : 25;
    const auto turn = [&](const std::string& n, double x, double twist) {
        const Joint* j = rig.joint(n);
        const Id id = part(s, root, n);
        if (j && id) s.find(id)->local.rot = (j->rest * Quat::axisAngle({1, 0, 0}, rad(x)) * Quat::axisAngle({0, 0, 1}, rad(twist))).normalized();
    };
    const auto get = [&](const char* k, double lo, double hi) { return std::clamp(g.number(k, 0), lo, hi); };
    turn("mandibula", get("jaw", 0, 1) * open, 0);
    for (const int side : {1, -1}) {
        const std::string e = side > 0 ? "_izq" : "_der";
        // "wink": solo se cierra el ojo izquierdo.
        turn("parpado" + e, (side > 0 && g.boolean("wink", false) ? 1.0 : get("lids", -1, 1)) * 112, get("anger", -1, 1) * 30 * side);
        if (!g["ears"].isNull()) turn("oreja" + e, get("ears", -1, 1) * 62, 0);
    }
}
void applyExpression(Scene& s, Id root, const Rig& rig, const Json& face) {
    if (Node* r = s.find(root); r && r->body) {
        r->face = std::make_shared<const Face>(faceFromJson(face["face"].isNull() ? Json::object() : face["face"]));
        return;
    }
    const Id head = part(s, root, "cabeza");
    if (!head) return;
    const double unit = s.find(head)->shape.dims.x;
    struct Change { Id id; const Json* j; };
    std::vector<Change> all;
    for (const Json& k : face["parts"].items()) if (const Id id = part(s, root, k["part"].string())) all.push_back({id, &k});
    for (const Change& c : all) {
        const Json& k = *c.j;
        Node& n = *s.find(c.id);
        const Joint* j = rig.joint(n.name);
        if (!k["euler"].isNull() || !k["rot"].isNull()) n.local.rot = ((j ? j->rest : Quat{}) * jointRotation(k)).normalized();
        if (!k["pos"].isNull()) n.local.pos = vec(k["pos"]) * unit;
        if (!k["dims"].isNull()) {
            const Vec3 d = vec(k["dims"]) * unit;
            if (!(d.x > 0 && d.y > 0 && d.z > 0)) bad(tr("medida no válida en una expresión"));
            n.shape.dims = d;
        }
        n.visible = k.boolean("visible", n.visible);
    }
}
}  // namespace art
