#include "artcore/creature.hpp"
#include "artcore/construction.hpp"
#include <algorithm>
#include <map>
#include "artcore/body.hpp"
namespace art {
namespace {
using Line = std::vector<GuidePoint>;
struct Out {
    std::vector<GuideLine> lines;
    Id who = 0;
    Vec3 eye, view;
    bool ortho = false;
    void add(Line l, double w = 1) { if (l.size() > 1) lines.push_back({std::move(l), w, who}); }
    void curve(const Mat4& m, const std::vector<Vec3>& p, double w = 1) {
        Line l;
        for (const Vec3& q : p) l.push_back({m.point(q), {}, {}});
        add(std::move(l), w);
    }
    // Arco sobre un elipsoide: centro, radios y función que da el punto de la esfera unidad.
    template <class F>
    void onBall(const Mat4& m, const Vec3& r, F f, double w, int n = 48) {
        Line l;
        for (int i = 0; i <= n; ++i) {
            const Vec3 u = f(double(i) / n);
            const Vec3 g = normalized({u.x / r.x, u.y / r.y, u.z / r.z});
            l.push_back({m.point({u.x * r.x, u.y * r.y, u.z * r.z}), m.rotate(g), {}});
        }
        add(std::move(l), w);
    }
    // Contorno visto desde la cámara: en el espacio donde el elipsoide es una
    // esfera, es el corte con el plano polar del ojo.
    void outline(const Mat4& m, const Vec3& r, double w) {
        const Mat4 inv = m.rigidInverse();
        const Vec3 d = ortho ? inv.rotate(-view) : inv.point(eye);
        const Vec3 e{d.x / r.x, d.y / r.y, d.z / r.z};
        const double l = length(e);
        if (!ortho && l < 1.02) return;      // la cámara está dentro
        const Vec3 n = e * (1 / l), u = normalized(cross(std::fabs(n.z) < 0.9 ? Vec3{0, 0, 1} : Vec3{1, 0, 0}, n)), v = cross(n, u);
        const double h = ortho ? 0 : 1 / l, q = std::sqrt(1 - h * h);
        std::vector<Vec3> p;
        for (int i = 0; i <= 64; ++i) {
            const auto [s, c] = det::sincos(2 * kPi * (i % 64) / 64);
            const Vec3 a = n * h + u * (q * c) + v * (q * s);
            p.push_back({a.x * r.x, a.y * r.y, a.z * r.z});
        }
        curve(m, p, w);
    }
    // Bloque con dos bases rectangulares a lo largo de Z y su línea central.
    void block(const Mat4& m, double z0, Vec3 a, double z1, Vec3 b, Vec3 shift, double w, bool middle) {
        const auto P = [&](int i) {
            const Vec3& h = i & 4 ? b : a;
            return Vec3{(i & 1 ? h.x : -h.x) + (i & 4 ? shift.x : 0), (i & 2 ? h.y : -h.y) + (i & 4 ? shift.y : 0), i & 4 ? z1 : z0};
        };
        static const int face[6][4] = {{0, 2, 3, 1}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 4, 6, 2}, {1, 3, 7, 5}};
        Vec3 n[6], mid;
        for (int i = 0; i < 8; ++i) mid = mid + P(i) * 0.125;
        for (int f = 0; f < 6; ++f) {
            n[f] = normalized(cross(P(face[f][1]) - P(face[f][0]), P(face[f][2]) - P(face[f][0])));
            if (dot(n[f], P(face[f][0]) - mid) < 0) n[f] = -n[f];
        }
        for (int i = 0; i < 8; ++i)
            for (const int bit : {1, 2, 4}) {
                if (i & bit) continue;
                const int j = i | bit;
                Vec3 side[2];
                int k = 0;
                for (int f = 0; f < 6; ++f) {
                    const bool hasI = std::find(face[f], face[f] + 4, i) != face[f] + 4, hasJ = std::find(face[f], face[f] + 4, j) != face[f] + 4;
                    if (hasI && hasJ && k < 2) side[k++] = m.rotate(n[f]);
                }
                Line l;
                for (int q = 0; q <= 12; ++q) l.push_back({m.point(P(i) + (P(j) - P(i)) * (q / 12.0)), side[0], side[1]});
                add(std::move(l), w);
            }
        if (!middle) return;
        for (const int s : {0, 2}) {         // línea central por delante y por detrás
            Line l;
            const Vec3 p = (P(s) + P(s + 1)) * 0.5, e = (P(s + 4) + P(s + 5)) * 0.5, g = m.rotate(n[s ? 3 : 2]);
            for (int q = 0; q <= 12; ++q) l.push_back({m.point(p + (e - p) * (q / 12.0)), g, g});
            add(std::move(l), w * 0.55);
        }
    }
};
// Curva suave por unos pocos puntos (Catmull-Rom).
template <class T, class Mix>
std::vector<T> flow(const std::vector<T>& p, int steps, Mix mix) {
    std::vector<T> out;
    const int n = int(p.size());
    for (int i = 0; i + 1 < n; ++i)
        for (int k = 0; k < steps; ++k) {
            const double t = double(k) / steps, t2 = t * t, t3 = t2 * t;
            const double w[4] = {-0.5 * t + t2 - 0.5 * t3, 1 - 2.5 * t2 + 1.5 * t3, 0.5 * t + 2 * t2 - 1.5 * t3, -0.5 * t2 + 0.5 * t3};
            out.push_back(mix(p[size_t(std::max(i - 1, 0))], p[size_t(i)], p[size_t(i + 1)], p[size_t(std::min(i + 2, n - 1))], w));
        }
    out.push_back(p.back());
    return out;
}
struct Figure {
    const Body& body;
    PosedSkin posed;
    const Skin& skin;
    std::map<std::string, Mat4> bone;          // de la postura neutra a la actual
    std::map<std::string, size_t> index;
    size_t count = 0;                          // vértices de la piel
    double u, H;
    Figure(const Scene& s, size_t root, const std::vector<Mat4>& world) : body(*s.nodes()[root].body), posed(poseSkin(s, root, world)), skin(*posed.skin), u(skin.unit) {
        H = body.get("altura") / 100;
        for (size_t b = 0; b < skin.bones.size(); ++b) {
            const std::string& n = skin.bones[b].name;
            index[n] = b;
            bool gone = false;
            for (size_t k = b; !gone;) {       // lo que cuelga de un miembro que falta, tampoco se dibuja
                gone = std::find(body.missing.begin(), body.missing.end(), skin.bones[k].name) != body.missing.end();
                const Node* p = s.find(s.nodes()[posed.nodeOf[k]].parent);
                const auto up = p ? index.find(p->name) : index.end();
                if (up == index.end() || up->second == k) break;
                k = up->second;
            }
            if (!gone) bone[n] = world[posed.nodeOf[b]] * skin.bones[b].inverse;
        }
        count = skin.skinVertices;
    }
    bool has(const std::string& n) const { return bone.count(n) > 0; }
    // Sistema propio del hueso: origen en la articulación, +Z hacia la siguiente.
    Mat4 frame(const std::string& n) const { return bone.at(n) * skin.bones[index.at(n)].bind; }
    // Sistema de la cabeza, con origen en su centro y -Y al frente.
    Mat4 head() const { return bone.at("cabeza") * Pose{{}, skin.face.center}.matrix(); }
    // Tronco: altura 0 en la cadera y 1 en la base del cuello.
    double torsoZ(double t) const { return skin.hipZ + t * (skin.neckZ - skin.hipZ); }
};
constexpr const char* kSides[2] = {"_izq", "_der"};

void loomis(const Figure& f, Out& o) {
    const double u = f.u;
    if (f.has("cabeza")) {
        const Skin::FaceMap& k = f.skin.face;
        const double h = k.unit, R = 0.365 * h, cut = 0.245 * h, front = std::sqrt(R * R - cut * cut);
        const Mat4 m = f.head() * Pose{{}, {0, 0.045 * h, 0.5 * h - R}}.matrix();
        const Vec3 r{R, R, R};
        o.outline(m, r, 1);
        const auto around = [&](double z, double w) {   // paralelo a una altura
            const double c = std::sqrt(std::max(0.0, 1 - z * z));
            o.onBall(m, r, [&](double t) { const auto [s, q] = det::sincos(2 * kPi * t); return Vec3{c * s, -c * q, z}; }, w);
        };
        const double base = 0.5 * h - R, brow = (k.browZ * h - base) / R;
        around(brow, 0.9);
        o.onBall(m, r, [](double t) { const auto [s, q] = det::sincos(2 * kPi * t); return Vec3{0, -q, s}; }, 0.9);
        for (const double x : {cut, -cut}) {            // caras laterales aplanadas, con su cruz
            const Vec3 n = m.rotate({x > 0 ? 1.0 : -1.0, 0, 0});
            Line ring, up, across;
            for (int i = 0; i <= 40; ++i) { const auto [s, c] = det::sincos(2 * kPi * (i % 40) / 40); ring.push_back({m.point({x, front * c, front * s}), n, n}); }
            for (const double t : {-1.0, 0.0, 1.0}) { up.push_back({m.point({x, 0, front * t}), n, n}); across.push_back({m.point({x, front * t, 0}), n, n}); }
            o.add(ring, 0.8); o.add(up, 0.45); o.add(across, 0.45);
        }
        // Tercios de la cara (pelo, ceja, nariz y mentón) y mandíbula.
        const Mat4 g = f.head();
        const double third = k.browZ - k.noseZ, wide = 0.262 * f.body.get("cara");
        const auto level = [&](double z, double half, double depth, double w) {
            std::vector<Vec3> p;
            for (int i = 0; i <= 16; ++i) { const double t = i / 8.0 - 1; p.push_back({t * half * h, (-depth + 0.17 * t * t) * h, z * h}); }
            o.curve(g, p, w);
        };
        level(k.browZ + third, wide * 0.92, 0.375, 0.5);
        level(k.eyeZ, wide, 0.365, 0.45);
        level(k.noseZ, wide * 0.95, 0.375, 0.6);
        level(k.mouthZ, wide * 0.62, 0.375, 0.45);
        level(-0.485, 0.09, 0.345, 0.9);
        o.curve(g, {{0, -0.375 * h, k.browZ * h}, {0, -0.40 * h, k.noseZ * h}, {0, -0.385 * h, k.mouthZ * h}, {0, -0.345 * h, -0.485 * h}}, 0.8);
        for (const double s : {1.0, -1.0})
            o.curve(g, flow<Vec3>({{s * wide * h, -0.06 * h, 0.02 * h}, {s * 0.245 * h, -0.02 * h, -0.215 * h}, {s * 0.17 * h, -0.17 * h, -0.385 * h}, {s * 0.09 * h, -0.325 * h, -0.485 * h}}, 8,
                [](const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d, const double* w) { return a * w[0] + b * w[1] + c * w[2] + d * w[3]; }), 0.95);
    }
    const double chest = f.body.measure("pecho") / 100 / 5.5, hips = f.body.measure("cadera") / 100 / 5.59, span = f.skin.neckZ - f.skin.hipZ;
    if (f.has("torso")) {
        const Mat4 m = f.bone.at("torso") * Pose{{}, {0, 0.004 * f.H, f.torsoZ(0.70)}}.matrix();
        const Vec3 r{chest * 0.98, chest * 0.74, span * 0.31};
        o.outline(m, r, 1);
        o.onBall(m, r, [](double t) { const auto [s, c] = det::sincos(2 * kPi * t); return Vec3{0, -c, s}; }, 0.6);
        o.onBall(m, r, [](double t) { const auto [s, c] = det::sincos(2 * kPi * t); return Vec3{s, -c, 0}; }, 0.5);
        // Arco de las costillas.
        o.onBall(m, r, [](double t) { const double a = (t * 2 - 1) * 1.05; const auto [s, c] = det::sincos(a); const double z = -0.80 + 0.62 * (1 - std::fabs(t * 2 - 1)); return normalized(Vec3{s * 0.9, -c, z}); }, 0.55);
        if (f.has("brazo_izq") && f.has("brazo_der")) o.curve({}, {f.frame("brazo_izq").translation(), (f.bone.at("torso").point({0, 0, f.torsoZ(0.97)})), f.frame("brazo_der").translation()}, 0.9);
    }
    if (f.has("cadera")) {
        const Mat4 m = f.bone.at("cadera") * Pose{{}, {0, 0.004 * f.H, f.torsoZ(0.055)}}.matrix();
        const Vec3 r{hips * 1.0, hips * 0.74, span * 0.20};
        o.outline(m, r, 1);
        o.onBall(m, r, [](double t) { const auto [s, c] = det::sincos(2 * kPi * t); return Vec3{0, -c, s}; }, 0.5);
        o.onBall(m, r, [](double t) { const auto [s, c] = det::sincos(2 * kPi * t); return Vec3{s, -c, 0}; }, 0.5);
        if (f.has("torso") && f.has("cuello"))   // columna, de la pelvis a la nuca
            o.curve({}, flow<Vec3>({f.bone.at("cadera").point({0, 0.02 * u, f.torsoZ(0.0)}), f.bone.at("cadera").point({0, 0.03 * u, f.torsoZ(0.22)}), f.bone.at("torso").point({0, 0.05 * u, f.torsoZ(0.62)}), f.bone.at("torso").point({0, 0.03 * u, f.torsoZ(1.0)}), f.frame("cabeza").translation()}, 8,
                [](const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d, const double* w) { return a * w[0] + b * w[1] + c * w[2] + d * w[3]; }), 0.8);
    }
    // Miembros: bolas en las articulaciones, eje y volumen.
    for (const char* e : kSides) {
        const double b = f.body.measure("biceps") / 628, a = f.body.measure("antebrazo") / 628, t = f.body.measure("muslo") / 628, c = f.body.measure("pantorrilla") / 628;
        const auto limb = [&](const std::string& n, double r0, double belly) {
            if (!f.has(n + e)) return;
            const double L = f.skin.bones[f.index.at(n + e)].length;
            const Mat4 m = f.frame(n + e);
            o.outline(m, {r0, r0, r0}, 0.75);
            o.curve(m, {{0, 0, 0}, {0, 0, L}}, 0.45);
            o.outline(m * Pose{{}, {0, 0, L * 0.45}}.matrix(), {belly, belly, L * 0.50}, 0.95);
            o.onBall(m * Pose{{}, {0, 0, L * 0.45}}.matrix(), {belly, belly, L * 0.5}, [](double q) { const auto [s, k] = det::sincos(2 * kPi * q); return Vec3{s, k, 0}; }, 0.45);
        };
        limb("brazo", b * 0.95, b * 0.98);
        limb("antebrazo", b * 0.72, a * 0.95);
        limb("muslo", t * 0.86, t * 0.98);
        limb("pantorrilla", c * 1.02, c * 0.98);
        if (f.has(std::string("mano") + e)) {
            const double p = f.body.measure("mano") / 200;
            o.outline(f.frame(std::string("mano") + e) * Pose{{}, {0, 0, p * 0.55}}.matrix(), {p * 0.20, p * 0.44, p * 0.58}, 0.8);
            for (const char* d : {"indice", "medio", "anular", "menique", "pulgar"}) {
                const std::string k = d;
                if (!f.has(k + "2" + e)) continue;
                const Mat4 end = f.frame(k + "2" + e);
                o.curve({}, {f.frame(k + "1" + e).translation(), end.translation(), end.point({0, 0, p * 0.45})}, 0.5);
            }
        }
        if (f.has(std::string("pie") + e)) {
            const double g = f.body.measure("pie") / 100, z = 0.045 * f.H;
            const Mat4 m = f.frame(std::string("pie") + e);
            o.outline(m, {c * 0.62, c * 0.62, c * 0.62}, 0.6);
            o.outline(m * Pose{{}, {0, g * 0.22, z * 0.55}}.matrix(), {g * 0.18, g * 0.50, z * 0.48}, 0.85);
        }
    }
}

void bridgman(const Figure& f, Out& o) {
    const double u = f.u, h = f.skin.face.unit, H = f.H;
    const double chest = f.body.measure("pecho") / 100 / 5.5, hips = f.body.measure("cadera") / 100 / 5.59, waist = f.body.measure("cintura") / 100 / 5.59;
    if (f.has("cabeza")) {
        const double w = f.body.get("cara");
        const Mat4 m = f.head();
        o.block(m, -0.18 * h, {0.262 * w * h, 0.355 * h, 0}, 0.47 * h, {0.262 * w * h, 0.375 * h, 0}, {0, 0.01 * h, 0}, 1, true);
        // Cuña de la mandíbula, de la ceja al mentón.
        o.block(m * Pose{{}, {0, -0.19 * h, 0}}.matrix(), -0.49 * h, {0.115 * h, 0.115 * h, 0}, -0.18 * h, {0.235 * w * h, 0.185 * h, 0}, {0, 0.02 * h, 0}, 0.9, false);
        const double brow = f.skin.face.browZ, nose = f.skin.face.noseZ;
        const Vec3 n = m.rotate({0, -1, 0});
        for (const double z : {brow, nose}) {
            Line l;
            for (const double x : {-0.262, 0.0, 0.262}) l.push_back({m.point({x * w * h, (-0.352 - (z < 0 ? 0.02 : 0.0)) * h, z * h}), n, n});
            o.add(l, 0.6);
        }
        o.block(m * Pose{{}, {0, -0.37 * h, 0}}.matrix(), nose * h, {0.05 * h, 0.065 * h, 0}, (brow - 0.02) * h, {0.022 * h, 0.015 * h, 0}, {0, 0.03 * h, 0}, 0.7, false);
    }
    if (f.has("cuello")) {
        const double r = f.body.measure("cuello") / 628;
        o.block(f.frame("cuello"), -0.01 * u, {r * 0.95, r * 0.9, 0}, 0.095 * u, {r * 0.82, r * 0.82, 0}, {}, 0.7, false);
    }
    if (f.has("torso")) {
        const Mat4 m = f.bone.at("torso");
        o.block(m, f.torsoZ(0.40), {chest * 0.80, chest * 0.62, 0}, f.torsoZ(0.93), {chest * 1.0, chest * 0.58, 0}, {0, 0.012 * H, 0}, 1, true);
        // Costillas: el arco del pecho sobre la cara frontal.
        const Vec3 n = m.rotate({0, -1, 0});
        Line l;
        for (int i = 0; i <= 10; ++i) { const double t = i / 5.0 - 1; l.push_back({m.point({t * chest * 0.72, -chest * 0.625, f.torsoZ(0.56 - 0.12 * t * t)}), n, n}); }
        o.add(l, 0.6);
    }
    if (f.has("cadera")) o.block(f.bone.at("cadera"), f.torsoZ(-0.12), {hips * 0.74, hips * 0.60, 0}, f.torsoZ(0.20), {std::max(waist, hips * 0.9) * 1.02, hips * 0.62, 0}, {}, 1, true);
    if (f.has("torso") && f.has("cadera"))      // la cintura une los dos bloques
        for (const double x : {1.0, -1.0}) o.curve({}, {f.bone.at("cadera").point({x * waist * 0.93, 0, f.torsoZ(0.20)}), f.bone.at("torso").point({x * waist * 0.88, 0, f.torsoZ(0.40)})}, 0.8);
    for (const char* e : kSides) {
        const double b = f.body.measure("biceps") / 628, a = f.body.measure("antebrazo") / 628, t = f.body.measure("muslo") / 628, c = f.body.measure("pantorrilla") / 628;
        const auto limb = [&](const std::string& n, Vec3 r0, Vec3 r1) { if (f.has(n + e)) o.block(f.frame(n + e), 0, r0, f.skin.bones[f.index.at(n + e)].length, r1, {}, 0.9, false); };
        limb("brazo", {b * 0.95, b * 1.05, 0}, {b * 0.66, b * 0.72, 0});
        limb("antebrazo", {a * 0.95, a * 0.88, 0}, {a * 0.50, a * 0.62, 0});
        limb("muslo", {t * 0.92, t * 0.98, 0}, {t * 0.58, t * 0.64, 0});
        limb("pantorrilla", {c * 0.94, c * 0.98, 0}, {c * 0.50, c * 0.56, 0});
        if (f.has(std::string("mano") + e)) {
            const double p = f.body.measure("mano") / 200;
            o.block(f.frame(std::string("mano") + e), 0, {p * 0.16, p * 0.30, 0}, p, {p * 0.12, p * 0.42, 0}, {}, 0.8, false);
            if (f.has(std::string("medio1") + e)) {     // los dedos, como un solo bloque articulado
                const Mat4 m1 = f.frame(std::string("medio1") + e), m2 = f.frame(std::string("medio2") + e);
                o.block(m1, 0, {p * 0.42, p * 0.10, 0}, length(m2.translation() - m1.translation()), {p * 0.38, p * 0.09, 0}, {}, 0.7, false);
                o.block(m2, 0, {p * 0.38, p * 0.09, 0}, p * 0.52, {p * 0.28, p * 0.06, 0}, {}, 0.7, false);
            }
        }
        if (f.has(std::string("pie") + e)) {     // cuña del empeine a la punta
            const double g = f.body.measure("pie") / 100, z = 0.045 * H;
            const Mat4 m = f.frame(std::string("pie") + e) * Pose{Quat::axisAngle({1, 0, 0}, -kPi / 2), {0, -g * 0.24, z * 0.42}}.matrix();
            o.block(m, 0, {g * 0.13, z * 0.60, 0}, g * 0.98, {g * 0.17, z * 0.20, 0}, {0, -z * 0.36, 0}, 0.8, false);
        }
    }
}

// Reilly: puntos sobre la piel, buscados en la postura neutra y leídos en la actual.
struct Spot { const char* bone; double t, angle; };   // altura y ángulo (0 al frente, + hacia fuera)
void reilly(const Figure& f, Out& o) {
    const auto mix = [](const GuidePoint& a, const GuidePoint& b, const GuidePoint& c, const GuidePoint& d, const double* w) {
        const Vec3 n = normalized(b.n1 * (1 - w[2]) + c.n1 * w[2]);
        return GuidePoint{a.p * w[0] + b.p * w[1] + c.p * w[2] + d.p * w[3], n, n};
    };
    const Skin& k = f.skin;
    const auto take = [&](size_t v) { return GuidePoint{f.posed.pos[v] + f.posed.nrm[v] * (0.004 * f.u), f.posed.nrm[v], f.posed.nrm[v]}; };
    // Cara: (x, z) en altos de cabeza, mirando de frente.
    const auto face = [&](double x, double z, GuidePoint& g) {
        double best = 1e9;
        size_t at = 0;
        for (size_t v = 0; v < f.count; ++v) {
            const Vec3 q = (k.pos[v] - k.face.center) * (1 / k.face.unit);
            if (q.y > 0.10 || std::fabs(q.z - z) > 0.03) continue;
            const double d = (q.x - x) * (q.x - x) + (q.z - z) * (q.z - z) + (k.nrm[v].y > 0.3 ? 1 : 0);
            if (d < best) { best = d; at = v; }
        }
        if (best > 0.02) return false;
        g = take(at);
        return true;
    };
    const auto spot = [&](const std::string& name, double t, double angle, double side, GuidePoint& g) {
        if (!f.has(name)) return false;
        const bool trunk = name == "torso" || name == "cadera" || name == "cuello";
        const size_t b = f.index.at(name);
        const auto [sn, cs] = det::sincos(rad(angle));
        double best = 1e9;
        size_t at = 0;
        for (size_t v = 0; v < f.count; ++v) {
            Vec3 q;
            double dz;
            if (trunk) {
                q = k.pos[v];
                dz = q.z - (name == "cuello" ? k.neckZ + t * 0.09 * f.u : f.torsoZ(t));
                q = {q.x * side, -(q.y - 0.004 * f.H), 0};
                if (std::fabs(q.x) > 0.24 * f.u) continue;
            } else {
                q = k.bones[b].inverse.point(k.pos[v]);
                dz = q.z - t * k.bones[b].length;
                q = {q.x * side, q.y, 0};
            }
            if (std::fabs(dz) > 0.014 * f.u) continue;
            const double r = std::sqrt(q.x * q.x + q.y * q.y);
            if (r < 1e-6 || (!trunk && r > 0.16 * f.u)) continue;
            const double off = 1 - (q.x * sn + q.y * cs) / r;             // 0 en la dirección pedida
            const double d = off * 40 + std::fabs(dz) / f.u + (trunk ? -r * 0.2 : r * 0.5) / f.u;
            if (d < best) { best = d; at = v; }
        }
        if (best > 4) return false;
        g = take(at);
        return true;
    };
    const auto draw = [&](Line p, double w) { if (p.size() > 1) o.add(flow<GuidePoint>(p, 8, mix), w); };
    if (f.has("cabeza")) {
        const Skin::FaceMap& m = k.face;
        const double h = m.unit;
        o.outline(f.head() * Pose{{}, {0, 0.055 * h, 0.135 * h}}.matrix(), {0.325 * h, 0.405 * h, 0.365 * h}, 0.9);   // cráneo
        const auto rhythm = [&](std::vector<std::pair<double, double>> pts, double w, bool both) {
            for (const double s : {1.0, -1.0}) {
                Line l;
                GuidePoint g;
                for (const auto& [x, z] : pts) if (face(x * s, z, g)) l.push_back(g);
                draw(std::move(l), w);
                if (!both) break;
            }
        };
        rhythm({{0, 0.42}, {0, 0.26}, {0, m.browZ}, {0, m.noseZ}, {0, m.mouthZ}, {0, -0.47}}, 1, false);
        rhythm({{0, 0.33}, {0.16, 0.29}, {0.25, 0.17}, {0.265, m.browZ - 0.02}, {0.225, -0.14}, {0.13, -0.33}, {0.05, -0.45}, {0, -0.475}}, 1, true);       // óvalo de la cara
        rhythm({{0, m.browZ + 0.005}, {0.07, m.browZ + 0.02}, {0.16, m.browZ + 0.02}, {0.25, m.browZ - 0.03}}, 0.9, true);                                  // cejas
        rhythm({{0.025, m.browZ}, {0.05, m.eyeZ - 0.05}, {m.eyeX, m.eyeZ - 0.085}, {0.225, m.eyeZ - 0.03}, {0.235, m.browZ - 0.02}}, 0.75, true);           // cuenca
        rhythm({{0.03, m.browZ - 0.01}, {0.045, m.noseZ + 0.03}, {0.115, m.mouthZ + 0.03}, {0.135, m.mouthZ - 0.04}, {0.07, -0.43}, {0, -0.465}}, 0.9, true);  // hocico
        rhythm({{0.235, m.browZ - 0.02}, {0.20, -0.10}, {0.12, m.noseZ - 0.02}, {0.0, m.noseZ - 0.045}}, 0.75, true);                                        // pómulo a nariz
        rhythm({{0.245, -0.09}, {0.19, -0.23}, {0.105, m.mouthZ - 0.01}, {0, m.mouthZ - 0.05}}, 0.65, true);                                                // mandíbula a labio
        rhythm({{0, m.mouthZ}, {0.05, m.mouthZ + 0.004}, {0.105, m.mouthZ}}, 0.7, true);
    }
    const auto path = [&](std::vector<Spot> pts, double w) {
        for (int i = 0; i < 2; ++i) {
            const double s = i ? -1 : 1;
            Line l;
            GuidePoint g;
            for (const Spot& p : pts) {
                std::string n = p.bone;
                if (!f.index.count(n)) n += kSides[i];
                if (spot(n, p.t, p.angle, s, g)) l.push_back(g);
                else if (l.size() > 1) break;           // miembro que falta: la curva acaba ahí
            }
            draw(std::move(l), w);
        }
    };
    const auto centre = [&](std::vector<Spot> pts, double w) {
        Line l;
        GuidePoint g;
        for (const Spot& p : pts) if (spot(p.bone, p.t, p.angle, 1, g)) l.push_back(g);
        draw(std::move(l), w);
    };
    centre({{"cuello", 0.6, 0}, {"torso", 0.97, 0}, {"torso", 0.75, 0}, {"torso", 0.50, 0}, {"torso", 0.28, 0}, {"cadera", 0.08, 0}, {"cadera", -0.06, 0}}, 1);
    centre({{"cuello", 0.7, 180}, {"torso", 0.95, 180}, {"torso", 0.70, 180}, {"torso", 0.45, 180}, {"torso", 0.25, 180}, {"cadera", 0.05, 180}}, 1);
    path({{"cuello", 0.9, 75}, {"cuello", 0.2, 40}, {"torso", 0.98, 4}}, 0.8);                                                                             // esternocleidomastoideo
    path({{"cuello", 0.8, 110}, {"torso", 0.98, 82}, {"brazo", 0.14, 62}, {"brazo", 0.36, 70}, {"brazo", 0.62, 40}, {"antebrazo", 0.02, 30}, {"antebrazo", 0.30, 60}, {"antebrazo", 0.95, 80}}, 1);   // hombro, brazo y pulgar
    path({{"torso", 0.74, 62}, {"brazo", 0.42, -40}, {"brazo", 0.75, -60}, {"antebrazo", 0.05, -60}, {"antebrazo", 0.35, -70}, {"antebrazo", 0.95, -70}}, 0.8);                                      // axila a muñeca
    path({{"torso", 0.97, 6}, {"torso", 0.80, 45}, {"torso", 0.62, 68}, {"torso", 0.40, 72}, {"torso", 0.24, 70}, {"cadera", 0.06, 78}, {"muslo", 0.15, 70}, {"muslo", 0.50, 60}, {"muslo", 0.90, 40}, {"pantorrilla", 0.10, 20}, {"pantorrilla", 0.45, 30}, {"pantorrilla", 0.95, 60}}, 1);  // costado y pierna
    path({{"torso", 0.66, 0}, {"torso", 0.58, 34}, {"torso", 0.66, 62}, {"torso", 0.80, 58}}, 0.75);                                                       // pectoral
    path({{"torso", 0.52, 0}, {"torso", 0.44, 28}, {"torso", 0.38, 56}}, 0.7);                                                                             // costillas
    path({{"torso", 0.24, 66}, {"cadera", 0.10, 36}, {"cadera", -0.04, 6}}, 0.85);                                                                         // ingle
    path({{"cadera", -0.02, 12}, {"muslo", 0.20, -40}, {"muslo", 0.55, -60}, {"muslo", 0.92, -70}, {"pantorrilla", 0.12, -80}, {"pantorrilla", 0.35, -100}, {"pantorrilla", 0.95, -90}}, 0.9);       // cara interna de la pierna
    path({{"torso", 0.95, 178}, {"torso", 0.78, 140}, {"torso", 0.60, 125}, {"torso", 0.40, 150}, {"torso", 0.24, 176}}, 0.8);                             // dorsal
    path({{"torso", 0.22, 172}, {"cadera", 0.08, 140}, {"cadera", -0.05, 130}, {"muslo", 0.20, 150}, {"muslo", 0.60, 170}, {"muslo", 0.98, 180}, {"pantorrilla", 0.28, 170}, {"pantorrilla", 0.95, 180}}, 0.9);  // glúteo a talón
}
// Personajes de piezas y animales: volúmenes de cada pieza.
void pieces(const Scene& s, Id root, const std::vector<Mat4>& world, Method m, Out& o) {
    const Node* who = s.find(root);
    std::vector<Mat4> bones;                    // de la postura de reposo a la actual
    const Creature shape = who && who->creature ? grownHead(*who->creature) : Creature{};
    if (who && who->creature)
        for (const Creature::Bone& b : shape.bones) {
            Mat4 back = boneRest(b).rigidInverse();
            for (auto& line : back.m) line[3] *= who->size;
            const Id id = s.findPart(b.name, root);
            size_t at = 0;
            while (at < s.nodes().size() && s.nodes()[at].id != id) ++at;
            bones.push_back(at < s.nodes().size() ? world[at] * back : back);
        }
    if (who && who->creature)                   // animal con piel: los volúmenes de cada hueso
        for (const Creature::Part& p : shape.parts) {
            const double k = who->size, big = std::max({p.shape.dims.x, p.shape.dims.y, p.shape.kind == 1 ? 0.0 : p.shape.dims.z}) * k;
            double all = 0;
            for (const Creature::Part& q : shape.parts) all = std::max(all, std::max(q.shape.dims.x, q.shape.dims.y) * k);
            if (p.shape.step == 1 || p.shape.kind > 1 || big < all * 0.10) continue;
            for (int side = 0; side < (p.shape.both ? 2 : 1); ++side) {
                std::string name = shape.bones[size_t(p.bone)].name;
                size_t bone = size_t(p.bone);
                if (side && name.size() > 4 && !name.compare(name.size() - 4, 4, "_izq")) { name.replace(name.size() - 4, 4, "_der"); for (size_t q = 0; q < bones.size(); ++q) if (shape.bones[q].name == name) bone = q; }
                const double sx = side ? -1 : 1;
                const Vec3 a = Vec3{p.shape.pos.x * sx, p.shape.pos.y, p.shape.pos.z} * k, e = Vec3{p.shape.to.x * sx, p.shape.to.y, p.shape.to.z} * k, d = p.shape.dims * k;
                if (p.shape.kind == 1) {
                    const Vec3 z = normalized(e - a), x = normalized(cross(std::fabs(z.x) < 0.9 ? Vec3{1, 0, 0} : Vec3{0, 1, 0}, z)), y = cross(z, x);
                    Mat4 f;
                    const Vec3 col[4] = {x, y, z, a};
                    for (int j = 0; j < 4; ++j) { f.m[0][j] = col[j].x; f.m[1][j] = col[j].y; f.m[2][j] = col[j].z; }
                    const double l = length(e - a), r = (d.x + d.y) / 2;
                    if (m == Method::Bridgman) o.block(bones[bone] * f, 0, {d.x * 0.85, d.x * 0.85, 0}, l, {d.y * 0.85, d.y * 0.85, 0}, {}, 0.9, false);
                    else { o.outline(bones[bone] * f * Pose{{}, {0, 0, l / 2}}.matrix(), {r, r, l / 2 + r * 0.6}, 0.8); o.curve(bones[bone] * f, {{0, 0, 0}, {0, 0, l}}, 0.45); }
                } else {
                    const Mat4 f = bones[bone] * Pose{Quat::euler(rad(p.shape.euler.x), rad(p.shape.euler.y) * sx, rad(p.shape.euler.z) * sx), a}.matrix();
                    if (m == Method::Bridgman) o.block(f, -d.z * 0.85, {d.x * 0.8, d.y * 0.8, 0}, d.z * 0.85, {d.x * 0.8, d.y * 0.8, 0}, {}, 0.9, false);
                    else { o.outline(f, d, 1); if (d.x > all * 0.4) o.onBall(f, d, [](double t) { const auto [sn, cs] = det::sincos(2 * kPi * t); return Vec3{0, cs, sn}; }, 0.45); }
                }
            }
        }
    for (size_t i = 0; i < s.nodes().size(); ++i) {
        const Node& n = s.nodes()[i];
        if (!n.visible || s.unitOf(n.id) != root || n.shape.type == ShapeType::None) continue;
        const Vec3 d = n.shape.dims;
        if (std::max({d.x, d.y, d.z}) < 0.03) continue;
        if (n.shape.type == ShapeType::Sphere) {
            if (m == Method::Bridgman) { o.block(world[i], -d.z * 0.85, {d.x * 0.8, d.y * 0.8, 0}, d.z * 0.85, {d.x * 0.8, d.y * 0.8, 0}, {}, 0.9, false); continue; }
            o.outline(world[i], d, 1);
            o.onBall(world[i], d, [](double t) { const auto [a, c] = det::sincos(2 * kPi * t); return Vec3{0, c, a}; }, 0.55);
            o.onBall(world[i], d, [](double t) { const auto [a, c] = det::sincos(2 * kPi * t); return Vec3{a, c, 0}; }, 0.55);
        } else if (n.shape.type == ShapeType::Capsule) {
            if (m == Method::Bridgman) { o.block(world[i], -d.x * 0.5, {d.x * 0.85, d.x * 0.85, 0}, d.z + d.y * 0.5, {d.y * 0.85, d.y * 0.85, 0}, {}, 0.9, false); continue; }
            const double r = (d.x + d.y) / 2;
            o.outline(world[i] * Pose{{}, {0, 0, d.z / 2}}.matrix(), {r, r, d.z / 2 + r}, 0.95);
            o.curve(world[i], {{0, 0, 0}, {0, 0, d.z}}, 0.5);
        }
    }
}
}  // namespace
std::vector<GuideLine> constructionLines(const Scene& s, Method m, const Camera& cam) {
    Out o;
    o.eye = cam.pose.pos;
    o.view = cam.pose.rot.rotate({0, 0, -1});
    o.ortho = cam.ortho;
    const std::vector<Mat4> world = s.worldMatrices();
    for (size_t i = 0; i < s.nodes().size(); ++i) {
        const Node& n = s.nodes()[i];
        if (!(n.body || n.jointed)) continue;
        bool shown = true;
        for (const Node* p = &n; p; p = s.find(p->parent)) shown &= p->visible;
        if (!shown) continue;
        o.who = n.id;
        if (!n.body) { pieces(s, n.id, world, m, o); continue; }
        const Figure f(s, i, world);
        if (m == Method::Loomis) loomis(f, o);
        else if (m == Method::Reilly) reilly(f, o);
        else bridgman(f, o);
    }
    return std::move(o.lines);
}
Scene withoutCharacters(const Scene& s) {
    Scene c = s;
    std::vector<Id> roots;
    for (const Node& n : c.nodes()) if (n.body || n.jointed) roots.push_back(n.id);
    const auto carrier = [&](const Node& n) {       // personaje que lleva este elemento
        const Node* p = &n;
        while (p && !p->body && !p->jointed) p = c.find(p->parent);
        return p ? p->id : 0;
    };
    for (const Id id : roots) {
        // Lo que lleva en la mano se conserva: es escenario.
        std::vector<Id> held;
        for (const Node& n : c.nodes()) {
            const Node* p = c.find(n.parent);
            if (p && carrier(n) == id && c.find(id)->body && p->shape.type == ShapeType::None && n.shape.type != ShapeType::None) held.push_back(n.id);
        }
        for (const Id h : held) c.reparent(h, 0);
        c.find(id)->visible = false;
    }
    return c;
}
}  // namespace art
