#include "nature.hpp"
#include <algorithm>
#include <cmath>
#include "artcore/project.hpp"
namespace art {
const std::vector<BuildingKind>& buildingKinds() {
    static const std::vector<BuildingKind> k = {{"", "Edificio"}, {"arbol", "Árbol o arbusto"}, {"montana", "Montaña"}, {"roca", "Roca"}, {"habitacion", "Habitación"}, {"terreno", "Terreno"}};
    return k;
}
const std::vector<BuildingParam>& natureParams(const std::string& kind) {
    static const std::vector<BuildingParam> tree = {
        {"tipo", "Tipo", "Forma", 0, 7, 0, 1, 0, {"Frondoso", "Copa plana (acacia)", "Pino", "Ciprés", "Sauce", "Álamo", "Arbusto", "Seco"}},
        {"alto", "Alto (m)", "Forma", 0.3, 40, 7, 0.1, 1, {}}, {"copa", "Ancho de la copa (m)", "Forma", 0.3, 30, 5, 0.1, 1, {}}, {"copa_base", "Dónde empieza la copa", "Forma", 0.05, 0.8, 0.38, 0.01, 2, {}},
        {"tronco", "Grosor del tronco (m)", "Forma", 0.02, 3, 0.36, 0.01, 2, {}}, {"densidad", "Densidad de la copa", "Forma", 0.4, 1.4, 1, 0.05, 2, {}}, {"inclinacion", "Inclinación (°)", "Forma", -35, 35, 0, 1, 0, {}},
        {"variacion", "Variación", "Forma", 0, 999, 1, 1, 0, {}},
        {"estacion", "Estación", "Estación", 0, 3, 1, 1, 0, {"Primavera", "Verano", "Otoño", "Invierno"}}, {"adorno", "Flores o frutos", "Estación", 0, 2, 0, 1, 0, {"Ninguno", "Flores", "Frutos"}},
        {"hojarasca", "Hojas en el suelo", "Estación", 0, 1, 0, 1, 0, {"No", "Sí"}}};
    static const std::vector<BuildingParam> hill = {
        {"tipo", "Relieve", "Forma", 0, 4, 0, 1, 0, {"Picos", "Colina", "Meseta", "Volcán", "Sierra"}},
        {"ancho", "Ancho (m)", "Forma", 5, 3000, 260, 5, 0, {}}, {"fondo", "Fondo (m)", "Forma", 5, 3000, 200, 5, 0, {}}, {"alto", "Alto (m)", "Forma", 1, 1500, 90, 1, 0, {}},
        {"aspereza", "Aspereza", "Forma", 0, 1, 0.7, 0.05, 2, {}}, {"variacion", "Variación", "Forma", 0, 999, 1, 1, 0, {}},
        {"nieve", "Nieve desde la cima", "Aspecto", 0, 1, 0.3, 0.02, 2, {}}, {"pinos", "Pinos en la falda", "Aspecto", 0, 120, 0, 1, 0, {}}};
    static const std::vector<BuildingParam> rock = {
        {"ancho", "Ancho (m)", "Forma", 0.1, 40, 1.4, 0.05, 2, {}}, {"fondo", "Fondo (m)", "Forma", 0.1, 40, 1.1, 0.05, 2, {}}, {"alto", "Alto (m)", "Forma", 0.05, 40, 0.8, 0.05, 2, {}},
        {"piezas", "Cuántas", "Forma", 1, 9, 1, 1, 0, {}}, {"aspereza", "Aspereza", "Forma", 0, 1, 0.5, 0.05, 2, {}}, {"variacion", "Variación", "Forma", 0, 999, 1, 1, 0, {}}};
    return kind == "montana" ? hill : kind == "roca" ? rock : tree;
}
const std::vector<BuildingPart>& natureParts(const std::string& kind) {
    static const std::vector<BuildingPart> tree = {{"tronco", "Tronco y ramas", {112, 82, 58}, "corteza"}, {"hojas", "Hojas", {86, 142, 62}, "hojas"}, {"adorno", "Flores o frutos", {240, 176, 200}, ""}};
    static const std::vector<BuildingPart> hill = {{"roca", "Roca", {128, 116, 106}, "monte"}, {"hierba", "Hierba", {104, 134, 74}, ""}, {"hojas", "Pinos", {52, 86, 58}, "hojas"}};
    static const std::vector<BuildingPart> rock = {{"roca", "Roca", {138, 130, 122}, "roca"}};
    return kind == "montana" ? hill : kind == "roca" ? rock : tree;
}
namespace {
struct Dice {
    uint32_t s;
    double operator()() { s = s * 1664525u + 1013904223u; uint32_t h = s; h = (h ^ (h >> 15)) * 2246822519u; return ((h ^ (h >> 13)) >> 8) / 16777216.0; }
    double between(double a, double b) { return a + (b - a) * (*this)(); }
};
struct Maker {
    const Building& b;
    std::vector<Node> out;
    double thin = 0;                                                    // una rama más fina que la malla se rompería
    Dice dice{uint32_t(b.get("variacion") + 0.5) * 7919u + 17u};
    double p(const char* k) const { return b.get(k); }
    int n(const char* k) const { return int(b.get(k) + 0.5); }
    void put(const std::string& name, Sculpt s, const char* part, Color c, double pattern, Id parent = 0, const Vec3& pos = {}) {
        if (s.parts.empty() && !(s.land.x > 0)) return;
        s.key = sculptToJson(s).dump();
        Node k;
        k.name = name; k.parent = parent; k.made = true; k.local.pos = pos;
        k.shape.type = ShapeType::Sculpt;
        k.shape.sculpt = std::make_shared<const Sculpt>(std::move(s));
        k.color = c; k.pattern = b.pattern(part); k.patternSize = pattern;
        out.push_back(std::move(k));
    }
    static SculptPart ball(const Vec3& c, const Vec3& r, double soft) { SculptPart q; q.pos = c; q.dims = r; q.soft = soft; return q; }
    static SculptPart cone(const Vec3& a, const Vec3& to, double ra, double rb, double soft) { SculptPart q; q.kind = 1; q.pos = a; q.to = to; q.dims = {ra, rb, 0.01}; q.soft = soft; return q; }
    // Rama con ramitas: cada una sale de la anterior, más fina y algo más vertical.
    void branch(Sculpt& s, const Vec3& from, const Vec3& dir, double len, double r, int depth, std::vector<Vec3>* tips) {
        Vec3 a = from, d = dir;
        const int k = 3;
        for (int i = 0; i < k; ++i) {
            d = normalized(d + Vec3{dice.between(-0.22, 0.22), dice.between(-0.22, 0.22), dice.between(-0.05, 0.22)});
            const Vec3 e = a + d * (len / k);
            const double r1 = r * (1 - 0.75 * i / k), r2 = r * (1 - 0.75 * (i + 1) / k);
            s.parts.push_back(cone(a, e, std::max(r1, thin), std::max(r2, thin), r1 * 0.5));
            a = e;
            if (depth > 0 && i > 0) {
                const double turn = dice.between(0, 2 * kPi);
                const auto [sn, cs] = det::sincos(turn);
                branch(s, a, normalized(d + Vec3{cs * 0.9, sn * 0.9, 0.25}), len * dice.between(0.45, 0.62), r2 * 0.75, depth - 1, tips);
            }
        }
        if (tips) tips->push_back(a);
    }
    void tree();
    void mountain();
    void rocks();
};
void Maker::tree() {
    const int kind = n("tipo"), season = n("estacion"), extra = n("adorno");
    const double H = p("alto"), W = p("copa"), base = p("copa_base") * H, R = std::min(p("tronco") / 2, H * 0.2), thick = p("densidad");
    const bool needles = kind == 2 || kind == 3, bush = kind == 6, bare = kind == 7 || (season == 3 && !needles);
    const auto [ls, lc] = det::sincos(rad(p("inclinacion")));
    const auto lean = [&, sn = ls, cs = lc](const Vec3& v) { return Vec3{v.x * cs + v.z * sn, v.y, v.z * cs - v.x * sn}; };
    // Color de las hojas: el elegido, o el de la estación con algo de variación.
    Color leaf = b.color("hojas");
    if (!b.colors.count("hojas")) {
        static const Color spring[3] = {{142, 186, 84}, {126, 176, 78}, {158, 194, 98}}, autumn[4] = {{214, 122, 42}, {196, 84, 40}, {222, 164, 56}, {172, 98, 46}};
        const int v = n("variacion");
        if (needles) leaf = kind == 2 ? Color{58, 98, 66} : Color{52, 92, 58};
        else if (season == 0) leaf = spring[v % 3];
        else if (season == 2) leaf = autumn[v % 4];
        else if (kind == 4) leaf = {128, 160, 78};
    }
    Sculpt wood, crown;
    std::vector<Vec3> tips;
    const double top = needles ? H * 0.96 : bare ? H * 0.72 : base + (H - base) * 0.45;
    if (!bush) {
        Vec3 a{0, 0, -0.05};
        const int k = 5;
        const double sway = needles || kind == 5 ? 0.005 : 0.013;
        std::vector<Vec3> trunk{a};
        for (int i = 1; i <= k; ++i) {
            const Vec3 e = lean({dice.between(-sway, sway) * H, dice.between(-sway, sway) * H, top * i / k});
            const double t0 = double(i - 1) / k, t1 = double(i) / k, end = needles ? 0.12 : 0.42;
            wood.parts.push_back(cone(a, e, R * 1.15 * (1 - (1 - end) * t0), R * 1.15 * (1 - (1 - end) * t1), R * 0.4));
            a = e;
            trunk.push_back(a);
        }
        for (int i = 0; i < 5; ++i) { const auto [s, c] = det::sincos(2 * kPi * (i + dice.between(-0.2, 0.2)) / 5); wood.parts.push_back(cone({c * R * 0.5, s * R * 0.5, R * 0.9}, {c * R * 2.1, s * R * 2.1, -R * 0.35}, R * 0.55, R * 0.18, R * 0.5)); }
        wood.cell = std::clamp(R * (bare ? 0.17 : 0.32), 0.012, bare ? 0.07 : 0.25);
        thin = wood.cell * 0.85;
        if (!needles) {
            const int m = bare ? 10 : 6;
            const double phase = dice.between(0, 2 * kPi);
            for (int i = 0; i < m; ++i) {
                const double t = bare ? 0.45 + 0.55 * i / (m - 1) : 0.62 + 0.38 * i / (m - 1);
                const auto [s, c] = det::sincos(phase + i * 2.399963);
                const size_t j = std::min(size_t(t * k), size_t(k - 1));
                const Vec3 at = trunk[j] + (trunk[j + 1] - trunk[j]) * (t * k - double(j));
                const double up = kind == 1 ? 0.55 : kind == 5 ? 1.8 : dice.between(0.55, 1.1);
                branch(wood, at, normalized(lean({c, s, up})), std::min(W * (bare ? 0.44 : 0.34), (H - at.z) * (bare ? 0.85 : 0.75)) * dice.between(0.85, 1.1), R * 0.42, bare ? 2 : 0, &tips);
            }
        }
        put("tronco", std::move(wood), "tronco", b.color("tronco"), std::max(0.2, R / 0.18));
    }
    if (bush && bare) {                                                 // arbusto sin hojas: varas desde el suelo
        wood.cell = std::clamp(H * 0.014, 0.008, 0.05);
        thin = wood.cell * 0.85;
        for (int i = 0; i < 12; ++i) {
            const auto [s, c] = det::sincos(i * 2.399963);
            const double q = 0.25 + 0.75 * std::sqrt((i + 0.5) / 12);
            branch(wood, {c * R * 0.4, s * R * 0.4, -0.02}, normalized(lean({c * q * W / H * 0.55, s * q * W / H * 0.55, 1})), H * dice.between(0.75, 1.0), std::max(thin * 1.5, H * 0.016), 1, nullptr);
        }
        put("varas", std::move(wood), "tronco", b.color("tronco"), 0.3);
    }
    if (bare) return;
    const double h = H - base;
    const auto blob = [&](const Vec3& c, const Vec3& r) { crown.parts.push_back(ball(lean(c), r * thick, W * 0.05)); };
    crown.rough = W * 0.030; crown.grain = 7.5 / std::max(W, 0.3); crown.seed = n("variacion"); crown.cell = std::max(W, h * 0.7) / 66;
    if (kind == 2) {                                                    // pino: pisos de ramas
        const int k = std::clamp(int(h / std::max(W * 0.20, 0.25)), 4, 11);
        for (int i = 0; i < k; ++i) {
            const double t = double(i) / k, r = W / 2 * (1 - t) * dice.between(0.92, 1.06) + W * 0.03, z = base + h * t, tall = h / k * 1.75;
            crown.parts.push_back(cone(lean({0, 0, z + r * 0.16}), lean({0, 0, z + tall}), r * 0.34, std::max(r * 0.10, W * 0.022), W * 0.02));
            const int m = 9;
            for (int q = 0; q < m; ++q) { const auto [s, c] = det::sincos(2 * kPi * (q + (i % 2) * 0.5 + dice.between(-0.12, 0.12)) / m); crown.parts.push_back(cone(lean({c * r * 0.15, s * r * 0.15, z + tall * 0.42}), lean({c * r, s * r, z - r * 0.10}), r * 0.24, r * 0.07, W * 0.025)); }
        }
        crown.rough = W * 0.014; crown.grain = 16 / std::max(W, 0.3); crown.cell = W / 62;
    } else if (kind == 3 || kind == 5) {                                // ciprés y álamo: llama
        const int k = 6;
        for (int i = 0; i < k; ++i) { const double t = (i + 0.5) / k, r = W / 2 * (kind == 3 ? 1.05 * std::sqrt(1 - t) * (0.72 + 0.5 * t) : 0.72 + 0.35 * det::sin(kPi * t)) ; blob({dice.between(-0.05, 0.05) * W, dice.between(-0.05, 0.05) * W, base + h * t}, {r, r, h / k * 1.15}); }
        crown.rough = W * 0.05; crown.grain = 9 / std::max(W, 0.3); crown.cell = std::max(W / 30, h / 90);
    } else if (kind == 1) {                                             // copa plana
        for (int i = 0; i < 8; ++i) { const auto [s, c] = det::sincos(i * 2.399963 + 0.4); const double q = W * 0.40 * std::sqrt((i + 0.3) / 8); blob({c * q, s * q, H - h * 0.20 - q * 0.10 + dice.between(-0.04, 0.04) * h}, {W * 0.20, W * 0.20, h * 0.17}); }
    } else if (kind == 4) {                                             // sauce: cortinas colgantes
        blob({0, 0, H - h * 0.28}, {W * 0.36, W * 0.36, h * 0.27});
        for (int i = 0; i < 26; ++i) {
            const auto [s, c] = det::sincos(i * 2.399963);
            const double q = W * (0.30 + 0.16 * ((i * 7) % 5) / 4.0), z = H - h * dice.between(0.30, 0.42), low = std::max(0.25, base * 0.35 + dice.between(0, 0.35) * h);
            crown.parts.push_back(cone(lean({c * q * 0.72, s * q * 0.72, z}), lean({c * q, s * q, z - h * 0.14}), W * 0.060, W * 0.052, W * 0.03));
            crown.parts.push_back(cone(lean({c * q, s * q, z - h * 0.14}), lean({c * q * 1.06, s * q * 1.06, low}), W * 0.052, W * 0.022, W * 0.03));
        }
        crown.rough = W * 0.016; crown.grain = 14 / std::max(W, 0.3); crown.cell = W / 70;
    } else {                                                            // frondoso y arbusto
        const double c0 = bush ? H * 0.42 : base + h * 0.50, rz = bush ? H * 0.42 : h * 0.34;
        blob({0, 0, c0}, {W * 0.34, W * 0.34, rz});
        const int k = 11;
        for (int i = 0; i < k; ++i) {
            const auto [s, c] = det::sincos(i * 2.399963 + dice.between(-0.3, 0.3));
            const double v = -0.55 + 1.5 * i / (k - 1), q = std::sqrt(std::max(0.05, 1 - v * v * 0.8)), r = W * dice.between(0.155, 0.215);
            blob({c * q * W * 0.31, s * q * W * 0.31, c0 + v * rz * 0.95}, {r, r, std::min(r, rz) * dice.between(0.78, 0.95)});
        }
    }
    const double grain = std::max(0.25, W / 6);
    put(bush ? "mata" : "copa", crown, "hojas", leaf, grain);
    if (extra) { out.back().pattern = extra == 1 ? "flor" : "fruto"; out.back().second = b.color("adorno"); if (extra == 2 && !b.colors.count("adorno")) out.back().second = {206, 52, 40}; }
    if (n("hojarasca")) {
        Sculpt litter;
        for (int i = 0; i < 46; ++i) { const auto [s, c] = det::sincos(i * 2.399963); const double q = W * 0.62 * std::sqrt((i + 0.5) / 46) * dice.between(0.85, 1.15); litter.parts.push_back(ball({c * q, s * q, 0.004}, {dice.between(0.05, 0.10), dice.between(0.04, 0.08), 0.016}, 0.004)); litter.parts.back().euler = {0, 0, dice.between(0, 180)}; }
        litter.cell = std::max(0.016, W / 260);
        put("hojas caídas", litter, "hojas", leaf, 1);
    }
}
void Maker::mountain() {
    Sculpt s;
    s.land = {p("ancho"), p("fondo"), p("alto")};
    s.relief = n("tipo"); s.rough = p("aspereza"); s.seed = n("variacion");
    s.cell = std::max(s.land.x, s.land.y) / 210;
    s.grain = 1;
    const double snow = p("alto") * (1 - p("nieve"));
    put("montaña", s, "roca", b.color("roca"), p("nieve") > 0.01 ? std::max(snow, 0.01) : p("alto") * 2);
    out.back().second = b.color("hierba");
    if (const int k = n("pinos")) {                                     // apoyados en la malla ya hecha
        const Mesh m = sculptMesh(*out.back().shape.sculpt);
        Sculpt wood;
        const double tall = std::clamp(p("alto") * 0.06, 0.6, 14.0);
        for (int i = 0, tries = 0; i < k && tries < k * 40; ++tries) {
            const size_t v = size_t(dice() * double(m.pos.size() - 1));
            const Vec3 q = m.pos[v];
            if (q.z < p("alto") * 0.01 || q.z > std::min(snow, p("alto") * 0.55) || m.nrm[v].z < 0.62) continue;
            const double t = tall * dice.between(0.7, 1.2);
            for (int j = 0; j < 3; ++j) wood.parts.push_back(cone(q + Vec3{0, 0, t * (0.15 + 0.25 * j)}, q + Vec3{0, 0, t * (0.55 + 0.24 * j)}, t * (0.19 - 0.045 * j), t * 0.015, t * 0.02));
            ++i;
        }
        wood.cell = std::max(tall / 14, std::cbrt(p("ancho") * p("fondo") * p("alto") / 6e6));
        put("pinos", wood, "hojas", b.color("hojas"), tall / 5);
    }
}
void Maker::rocks() {
    const int k = n("piezas");
    for (int i = 0; i < k; ++i) {
        const double f = i ? dice.between(0.35, 0.75) : 1, w = p("ancho") / 2 * f, d = p("fondo") / 2 * f, h = p("alto") * f;
        Sculpt s;
        s.parts.push_back(ball({0, 0, h * 0.38}, {w, d, h * 0.62}, h * 0.1));
        for (int c = 0; c < 9; ++c) {                                   // caras planas: se rebana con cajas
            const auto [sn, cs] = det::sincos(c * 2.399963 + dice.between(-0.3, 0.3));
            const double tilt = dice.between(5, 65), a = std::max(w, d) * 3, at = dice.between(0.66, 0.88);
            const auto [ts, tc] = det::sincos(rad(tilt));
            const Vec3 nrm{cs * tc, sn * tc, ts};
            const double reach = std::sqrt(nrm.x * nrm.x * w * w + nrm.y * nrm.y * d * d + nrm.z * nrm.z * h * h * 0.3844) * at;
            SculptPart q;
            q.kind = 2; q.step = 1; q.soft = h * 0.015;
            q.pos = Vec3{0, 0, h * 0.38} + nrm * (reach + a);
            q.dims = {a, a, a};
            q.euler = {0, -tilt, det::atan2(sn, cs) * 180 / kPi};
            s.parts.push_back(q);
        }
        s.rough = std::min({w, d, h}) * 0.10 * p("aspereza"); s.grain = 2.6 / std::max(0.05, std::min({w, d, h})); s.seed = n("variacion") + i * 31;
        s.cell = std::max({w, d, h}) / 26;
        const auto [sn, cs] = det::sincos(i * 2.399963 + dice.between(0, 1));
        const double away = i ? (p("ancho") + p("fondo")) / 4 * dice.between(0.95, 1.5) : 0;
        put("roca " + std::to_string(i + 1), s, "roca", b.color("roca"), std::max(0.2, w), 0, {cs * away, sn * away, 0});
    }
}
}  // namespace
std::vector<Node> natureNodes(const Building& b) {
    Maker m{b, {}};
    if (b.kind == "montana") m.mountain(); else if (b.kind == "roca") m.rocks(); else m.tree();
    return std::move(m.out);
}
}  // namespace art
