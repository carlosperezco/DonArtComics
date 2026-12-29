#include "artcore/i18n.hpp"
#include "artcore/body.hpp"
#include <algorithm>
#include <deque>
#include <mutex>
#include <stdexcept>
#include "artcore/project.hpp"
#include "field.hpp"
#include "parallel.hpp"
#include "artcore/creature.hpp"
namespace art {
namespace {
[[noreturn]] void bad(const std::string& s) { throw std::runtime_error("cuerpo: " + s); }
double mix(double a, double b, double t) { return a + (b - a) * t; }
double sat(double v) { return std::clamp(v, 0.0, 1.0); }
// Interpolación lineal en una tabla (x creciente).
double table(double x, std::initializer_list<std::pair<double, double>> t) {
    const std::pair<double, double>* p = t.begin();
    if (x <= p->first) return p->second;
    for (; p + 1 != t.end(); ++p)
        if (x <= p[1].first) return mix(p->second, p[1].second, (x - p->first) / (p[1].first - p->first));
    return p->second;
}
Vec3 vec(const Json& j, Vec3 def = {}) {
    if (j.isNull()) return def;
    const auto& a = j.items();
    if (a.size() != 3) bad(tr("un vector necesita 3 números"));
    for (const Json& v : a) if (!(std::fabs(v.number()) <= 360)) bad(tr("medida fuera de rango"));
    return {a[0].number(), a[1].number(), a[2].number()};
}
}  // namespace

const std::vector<BodyParam>& bodyParams() {
    static const std::vector<BodyParam> p = {
        {"altura", "Altura (cm)", "Cuerpo", 60, 230, 175, 1, 0},
        {"edad", "Edad", "Cuerpo", 2, 90, 30, 1, 0},
        {"sexo", "Masculino – femenino", "Cuerpo", 0, 1, 0, 0.05, 2},
        {"imc", "IMC", "Cuerpo", 14, 45, 23, 0.5, 1},
        {"musculo", "Musculatura", "Cuerpo", 0, 1, 0.3, 0.05, 2},
        {"hombros", "Hombros", "Cuerpo", 0.75, 1.35, 1, 0.01, 2},
        {"pecho", "Pecho", "Cuerpo", 0, 2, 1, 0.05, 2},
        {"cintura", "Cintura", "Cuerpo", 0.75, 1.4, 1, 0.01, 2},
        {"cadera", "Cadera", "Cuerpo", 0.75, 1.4, 1, 0.01, 2},
        {"encorvado", "Espalda encorvada", "Cuerpo", 0, 1, 0, 0.05, 2},
        {"cara", "Ancho de la cara", "Cara", 0.8, 1.25, 1, 0.01, 2},
        {"mandibula", "Mandíbula", "Cara", 0.6, 1.5, 1, 0.02, 2},
        {"menton", "Mentón", "Cara", 0.5, 1.6, 1, 0.02, 2},
        {"nariz", "Largo de la nariz", "Cara", 0.5, 1.8, 1, 0.02, 2},
        {"nariz_ancho", "Ancho de la nariz", "Cara", 0.6, 1.7, 1, 0.02, 2},
        {"ojos", "Tamaño de los ojos", "Cara", 0.7, 1.6, 1, 0.02, 2},
        {"ojos_sep", "Separación de los ojos", "Cara", 0.8, 1.25, 1, 0.01, 2},
        {"labios", "Labios", "Cara", 0.4, 1.9, 1, 0.05, 2},
        {"cejas", "Grosor de las cejas", "Cara", 0.3, 2.2, 1, 0.05, 2},
        {"orejas", "Orejas", "Cara", 0.5, 1.8, 1, 0.05, 2},
        {"barba", "Barba corta", "Cara", 0, 1, 0, 0.05, 2},
        {"pecas", "Pecas", "Cara", 0, 1, 0, 0.1, 1},
        {"ojos_forma", "Forma de los ojos", "Rasgos", 0, 6, 0, 1, 0, {"Normal", "Almendrados", "Redondos", "Rasgados", "Caídos", "Grandes, con brillos", "Muy abiertos, iris pequeño"}},
        {"parpado", "Párpado caído", "Rasgos", 0, 1, 0, 0.05, 2},
        {"pestanas", "Pestañas", "Rasgos", 0, 2, 1, 0.05, 2},
        {"cejas_forma", "Forma de las cejas", "Rasgos", 0, 4, 0, 1, 0, {"Normal", "Rectas", "Arqueadas", "En ángulo", "Caídas"}},
        {"nariz_forma", "Forma de la nariz", "Rasgos", 0, 5, 0, 1, 0, {"Recta", "Respingona", "Aguileña", "Redonda", "Chata", "Larga y fina"}},
        {"boca_ancho", "Ancho de la boca", "Rasgos", 0.6, 1.6, 1, 0.02, 2},
        {"arrugas", "Arrugas", "Rasgos", 0, 1, 0, 0.05, 2},
        {"ojeras", "Ojeras", "Rasgos", 0, 1, 0, 0.05, 2},
    };
    return p;
}
const std::vector<BodyMeasure>& bodyMeasures() {
    static const std::vector<BodyMeasure> m = {
        {"cabeza", "Alto de la cabeza", 10, 45},      {"cuello", "Contorno del cuello", 18, 70},
        {"hombros", "Ancho de hombros", 18, 75},      {"pecho", "Contorno de pecho", 40, 180},
        {"cintura", "Contorno de cintura", 35, 200},  {"cadera", "Contorno de cadera", 40, 200},
        {"biceps", "Contorno de bíceps", 10, 70},     {"antebrazo", "Contorno de antebrazo", 9, 50},
        {"muslo", "Contorno de muslo", 20, 110},      {"pantorrilla", "Contorno de pantorrilla", 12, 70},
        {"brazo_largo", "Largo del brazo", 10, 55},   {"antebrazo_largo", "Largo del antebrazo", 8, 45},
        {"mano", "Largo de la mano", 6, 32},          {"pierna", "Altura de la cadera", 20, 140},
        {"pie", "Largo del pie", 8, 42},
    };
    return m;
}
const std::vector<BodyPlace>& markPlaces() {
    static const std::vector<BodyPlace> p = {
        {"brazo_izq", "Brazo izquierdo"}, {"brazo_der", "Brazo derecho"}, {"antebrazo_izq", "Antebrazo izquierdo"}, {"antebrazo_der", "Antebrazo derecho"},
        {"mano_izq", "Mano izquierda"}, {"mano_der", "Mano derecha"}, {"torso", "Torso"}, {"cuello", "Cuello"}, {"cabeza", "Cara y cabeza"},
        {"muslo_izq", "Muslo izquierdo"}, {"muslo_der", "Muslo derecho"}, {"pantorrilla_izq", "Pantorrilla izquierda"}, {"pantorrilla_der", "Pantorrilla derecha"}};
    return p;
}
const std::vector<BodyPlace>& missingPlaces() {
    static const std::vector<BodyPlace> p = {
        {"mano_izq", "Mano izquierda"}, {"mano_der", "Mano derecha"}, {"antebrazo_izq", "Antebrazo izquierdo"}, {"antebrazo_der", "Antebrazo derecho"},
        {"brazo_izq", "Brazo izquierdo"}, {"brazo_der", "Brazo derecho"}, {"pie_izq", "Pie izquierdo"}, {"pie_der", "Pie derecho"},
        {"pantorrilla_izq", "Pierna izquierda, desde la rodilla"}, {"pantorrilla_der", "Pierna derecha, desde la rodilla"}, {"muslo_izq", "Pierna izquierda entera"}, {"muslo_der", "Pierna derecha entera"}};
    return p;
}
// Los peinados y gorros están hechos para el ancho normal, con un poco de holgura.
double headWide(const Body& b) { return std::max(1.0, b.get("cara") / 1.01); }
double Body::get(const std::string& key) const {
    const auto i = params.find(key);
    if (i != params.end()) return i->second;
    for (const BodyParam& p : bodyParams()) if (key == p.key) return p.def;
    return 0;
}
Color Body::color(const std::string& key) const {
    const auto i = colors.find(key);
    if (i != colors.end()) return i->second;
    if (key == "pelo") return {60, 42, 32};
    if (key == "ojos") return {92, 64, 40};
    const Color skin = key == "piel" ? Color{232, 184, 150} : color("piel");
    if (key == "labios") return {uint8_t(skin.r * 0.86), uint8_t(skin.g * 0.62), uint8_t(skin.b * 0.62)};
    return skin;
}
double Body::measure(const std::string& key) const {
    const auto fixed = params.find("cm_" + key);
    if (fixed != params.end()) return fixed->second;
    const double H = get("altura"), f = get("sexo"), age = get("edad"), m = get("musculo") - 0.3;
    const double kid = sat((17 - age) / 13), fat = (get("imc") - (age < 17 ? mix(21.5, 16, kid) : 23)) / 10 - 0.35 * m;
    // Contornos como fracción de la altura: hombre, mujer y niño.
    const auto girth = [&](double man, double woman, double child, double perFat, double perMuscle) {
        return H * mix(mix(man, woman, f), child, kid) * std::max(0.4, 1 + perFat * fat + perMuscle * m);
    };
    if (key == "cabeza") return H * mix(table(age, {{2, 0.205}, {5, 0.178}, {10, 0.157}, {15, 0.139}, {20, 0.1315}}), 0.1315 * 22.5 / 23, 0);
    if (key == "cuello") return girth(0.212, 0.183, 0.215, 0.22, 0.32);
    if (key == "hombros") return H * mix(mix(0.246, 0.218, f), 0.23, kid) * get("hombros") * (1 + 0.04 * fat + 0.12 * m);
    if (key == "pecho") return girth(0.56, 0.505, 0.53, 0.30, 0.22) * mix(1, get("hombros"), 0.5);
    if (key == "cintura") return girth(0.462, 0.402, 0.475, 0.58, 0.02) * get("cintura");
    if (key == "cadera") return girth(0.54, 0.578, 0.545, 0.34, 0.06) * get("cadera");
    if (key == "biceps") return girth(0.172, 0.148, 0.158, 0.34, 0.52);
    if (key == "antebrazo") return girth(0.152, 0.133, 0.145, 0.20, 0.40);
    if (key == "muslo") return girth(0.322, 0.342, 0.305, 0.36, 0.30);
    if (key == "pantorrilla") return girth(0.212, 0.208, 0.205, 0.24, 0.34);
    if (key == "brazo_largo") return H * mix(mix(0.178, 0.172, f), 0.165, kid);
    if (key == "antebrazo_largo") return H * mix(mix(0.148, 0.142, f), 0.135, kid);
    if (key == "mano") return H * mix(mix(0.109, 0.105, f), 0.108, kid);
    if (key == "pierna") return H * table(age, {{2, 0.43}, {5, 0.465}, {10, 0.50}, {15, 0.522}, {18, 0.525}});
    if (key == "pie") return H * mix(mix(0.150, 0.144, f), 0.152, kid);
    bad(tr("medida desconocida: ") + key);
}
Body Body::fromJson(const Json& j) {
    Body b;
    if (!j["params"].isNull())
        for (const auto& [k, v] : j["params"].members()) {
            double lo = 0, hi = 0;
            for (const BodyParam& p : bodyParams()) if (k == p.key) { lo = p.lo; hi = p.hi; }
            for (const BodyMeasure& p : bodyMeasures()) if (k == std::string("cm_") + p.key) { lo = p.lo; hi = p.hi; }
            if (k == "ojo_izq" || k == "ojo_der") hi = 3;           // 0 normal, 1 cerrado, 2 falta, 3 ciego
            if (hi > lo) b.params[k] = std::clamp(v.number(), lo, hi);  // lo desconocido se ignora
        }
    if (!j["colors"].isNull()) for (const auto& [k, v] : j["colors"].members()) b.colors[k] = colorFromJson(v, {});
    if (!j["wear"].isNull()) for (const Json& w : j["wear"].items()) b.wear.push_back(w);
    if (!j["missing"].isNull()) for (const Json& w : j["missing"].items()) b.missing.push_back(w.string());
    if (!j["marks"].isNull()) for (const Json& w : j["marks"].items()) b.marks.push_back(w);
    if (b.wear.size() > 60 || b.marks.size() > 60) bad(tr("demasiadas prendas o marcas"));
    return b;
}
Json Body::toJson() const {
    Json o = Json::object(), p = Json::object(), c = Json::object(), w = Json::array(), m = Json::array();
    for (const auto& [k, v] : params) p.set(k, v);
    for (const auto& [k, v] : colors) c.set(k, colorToJson(v));
    for (const Json& g : wear) w.push(g);
    for (const std::string& g : missing) m.push(g);
    o.set("params", std::move(p));
    o.set("colors", std::move(c));
    o.set("wear", std::move(w));
    if (!missing.empty()) o.set("missing", std::move(m));
    if (!marks.empty()) {
        Json k = Json::array();
        for (const Json& g : marks) k.push(g);
        o.set("marks", std::move(k));
    }
    return o;
}
Json faceToJson(const Face& f) {
    Json o = Json::object();
    const Face d;
    const auto put = [&](const char* k, double v, double def) { if (v != def) o.set(k, v); };
    put("eyeL", f.eyeL, d.eyeL); put("eyeR", f.eyeR, d.eyeR);
    put("browLift", f.browLift, 0); put("browTilt", f.browTilt, 0); put("browLiftR", f.browLiftR, 0);
    put("mouthCurve", f.mouthCurve, 0); put("mouthOpen", f.mouthOpen, 0); put("mouthWidth", f.mouthWidth, 1); put("teeth", f.teeth, 0);
    put("gazeX", f.gazeX, 0); put("gazeY", f.gazeY, 0);
    put("smile", f.smile, 0); put("pupil", f.pupil, 1); put("mouthSkew", f.mouthSkew, 0); put("mouthWave", f.mouthWave, 0); put("tongue", f.tongue, 0); put("fangs", f.fangs, 0);
    put("blush", f.blush, 0); put("sweat", f.sweat, 0); put("tears", f.tears, 0); put("vein", f.vein, 0); put("mark", f.mark, 0);
    return o;
}
Face faceFromJson(const Json& j, const Face& base) {
    Face f = base;
    const auto get = [&](const char* k, double& v, double lo, double hi) { v = std::clamp(j.number(k, v), lo, hi); };
    get("eyeL", f.eyeL, 0, 1.6); get("eyeR", f.eyeR, 0, 1.6);
    get("browLift", f.browLift, -1.5, 2); get("browTilt", f.browTilt, -1.5, 1.5); get("browLiftR", f.browLiftR, -2, 2);
    get("mouthCurve", f.mouthCurve, -1.5, 1.5); get("mouthOpen", f.mouthOpen, 0, 1); get("mouthWidth", f.mouthWidth, 0.3, 1.6); get("teeth", f.teeth, 0, 1);
    get("gazeX", f.gazeX, -1, 1); get("gazeY", f.gazeY, -1, 1);
    get("smile", f.smile, 0, 1); get("pupil", f.pupil, 0.3, 1.8); get("mouthSkew", f.mouthSkew, -1, 1); get("mouthWave", f.mouthWave, 0, 1); get("tongue", f.tongue, 0, 1); get("fangs", f.fangs, 0, 1);
    get("blush", f.blush, 0, 1); get("sweat", f.sweat, 0, 1); get("tears", f.tears, 0, 2); get("vein", f.vein, 0, 1); get("mark", f.mark, 0, 5);
    return f;
}

namespace {
// Espalda encorvada: cuánto se desplaza cada altura del tronco. La piel se modela
// recta; la columna se curva al colocarla, y cuello y brazos parten de ese punto.
struct Stoop {
    double size = 0, from = 0, span = 1;
    Stoop(const Body& b, double hipZ, double neckZ) : size(b.get("encorvado") * b.get("altura") / 100), from(hipZ + 0.10 * (neckZ - hipZ)), span(0.90 * (neckZ - hipZ)) {}
    double at(double z) const { return sat((z - from) / span); }
    Vec3 shift(double z) const { const double t = at(z); return {0, size * (0.034 * det::sin(kPi * t) - 0.078 * t * t), -0.024 * size * t * t}; }
    double slope(double z) const { const double t = at(z); return t <= 0 || t >= 1 ? 0 : size * (0.034 * kPi * det::cos(kPi * t) - 0.156 * t) / span; }
};
// Separa del cuerpo un brazo que cuelga; los levantados no cambian.
Quat openArm(const Quat& q, double angle) {
    const double down = sat((-q.rotate({0, 0, 1}).z - 0.35) / 0.5);
    return down > 0 && angle != 0 ? (Quat::axisAngle({0, 1, 0}, -angle * down) * q).normalized() : q;
}
constexpr const char* kFingers[5] = {"pulgar", "indice", "medio", "anular", "menique"};
// Medidas en metros y posición de las articulaciones en postura neutra.
struct Frame {
    double H, u, head, neckR, shoulder, chestW, chestD, waistW, waistD, hipW, hipD, biceps, fore, thighR, calf;
    double spread = 0;
    double upper, lower, hand, hipZ, foot, ankle, thigh, shin, shoulderZ, neckZ, atlasZ, hipX, f, kid, m, fat, def, palm, torsoZ;
    std::array<double, 5> finger;
    std::vector<Node> nodes;
    std::vector<Pose> bind;                    // postura neutra: brazos abiertos
    std::map<std::string, int> at;
    explicit Frame(const Body& b) {
        const auto cm = [&](const char* k) { return b.measure(k) / 100; };
        H = b.get("altura") / 100; f = b.get("sexo"); m = b.get("musculo");
        kid = sat((17 - b.get("edad")) / 13);
        fat = (b.get("imc") - mix(23, 17, kid)) / 10;
        def = sat(m * 1.25 - 0.18 - std::max(0.0, fat) * 0.9) * (1 - 0.45 * f);  // cuánto se marcan los músculos
        u = H / 1.75;
        const double tau = 2 * kPi;
        head = cm("cabeza"); neckR = cm("cuello") / tau; shoulder = cm("hombros") / 2 - 0.030 * u;
        chestW = cm("pecho") / tau / 0.875; chestD = chestW * 0.72;
        waistW = cm("cintura") / tau / 0.89; waistD = waistW * mix(0.75, 0.92, sat(fat));
        hipW = cm("cadera") / tau / 0.89; hipD = hipW * 0.76;
        biceps = cm("biceps") / tau; fore = cm("antebrazo") / tau; thighR = cm("muslo") / tau; calf = cm("pantorrilla") / tau;
        upper = cm("brazo_largo"); lower = cm("antebrazo_largo"); hand = cm("mano");
        hipZ = cm("pierna"); foot = cm("pie"); ankle = 0.045 * H;
        thigh = (hipZ - ankle) * 0.505; shin = hipZ - ankle - thigh;
        const double chin = H - head;
        neckZ = chin - mix(0.040, 0.024, kid) * H;     // base del cuello
        shoulderZ = neckZ - 0.030 * H;
        atlasZ = chin + 0.16 * head;
        hipX = hipW * 0.52;
        torsoZ = 0.042 * H;
        palm = hand * 0.5;
        finger = {hand * 0.33, hand * 0.43, hand * 0.49, hand * 0.45, hand * 0.35};

        add("cadera", "", {0, 0, hipZ});
        add("torso", "cadera", {0, 0, torsoZ});
        add("cuello", "torso", {0, 0.012 * H, neckZ - hipZ - torsoZ});
        add("cabeza", "cuello", {0, -0.008 * H, atlasZ - neckZ});
        add("pelo1", "cabeza", {0, 0.40 * head, 0.52 * head}, {0, 0, 0});
        add("pelo2", "pelo1", {0, 0.10 * head, -0.55 * head}, {0, 0, 0});
        for (const int s : {1, -1}) {
            const std::string e = s > 0 ? "_izq" : "_der";
            add("brazo" + e, "torso", {s * shoulder, 0.008 * H, shoulderZ - hipZ - torsoZ}, {180, -8.0 * s, 0}, {180, -52.0 * s, 0});
            add("antebrazo" + e, "brazo" + e, {0, 0, upper});
            add("mano" + e, "antebrazo" + e, {0, 0, lower});
            for (int k = 0; k < 5; ++k) {
                const std::string n = kFingers[k];
                const double w = palm * 0.40;
                if (k == 0) {
                    // El pulgar nace junto a la muñeca y mira hacia los demás.
                    add(n + "1" + e, "mano" + e, {-s * 0.10 * palm, 0.30 * palm, 0.26 * palm}, {-38, -10.0 * s, 25.0 * s});
                    add(n + "2" + e, n + "1" + e, {0, 0, finger[0] * 0.56});
                } else {
                    const double y = w * (1 - (k - 1) * 0.68), z = palm * (k == 2 ? 1.0 : k == 1 || k == 3 ? 0.97 : 0.90);
                    // Reposo algo curvado; en postura neutra, rectos y separados.
                    const double open = (2.4 - k) * 5.0;
                    link(n + "1" + e, "mano" + e, {0, y, z}, Quat::axisAngle({1, 0, 0}, rad(-open * 0.4)) * Quat::euler(0, 0, rad(90.0 * s)) * Quat::axisAngle({1, 0, 0}, rad(-18.0 - 3 * k)),
                        Quat::axisAngle({1, 0, 0}, rad(-open)) * Quat::euler(0, 0, rad(90.0 * s)));
                    link(n + "2" + e, n + "1" + e, {0, 0, finger[size_t(k)] * 0.47}, Quat::axisAngle({1, 0, 0}, rad(-24)), Quat{});
                }
            }
            add("muslo" + e, "cadera", {s * hipX, 0, 0}, {180, 0, 0}, {180, -9.0 * s, 0});
            add("pantorrilla" + e, "muslo" + e, {0, 0, thigh});
            add("pie" + e, "pantorrilla" + e, {0, 0, shin}, {0, 0, 0}, {0, 9.0 * s, 0});
        }
        // Con un tronco ancho los brazos no caben pegados al cuerpo: cuelgan más abiertos.
        const double belly = waistW * (1 + 0.12 * sat(fat)) + fore * 0.9 + 0.012 * u - shoulder, side = chestW * 0.94 + biceps * 0.9 - shoulder;
        spread = std::clamp(std::max(det::atan2(belly, upper), det::atan2(side, upper * 0.5)) - rad(9.5), 0.0, rad(34));
        for (const char* n : {"brazo_izq", "brazo_der"}) { Quat& q = nodes[size_t(at.at(n))].local.rot; q = openArm(q, n[6] == 'i' ? spread : -spread); }
        if (const Stoop bent(b, hipZ, neckZ); bent.size > 0) {
            const auto move = [&](const char* n, const Vec3& d) { Vec3& p = nodes[size_t(at.at(n))].local.pos; p = p + d; };
            move("cuello", bent.shift(neckZ));
            move("cabeza", {0, -0.026 * bent.size, -0.012 * bent.size});
            for (const char* n : {"brazo_izq", "brazo_der"}) move(n, bent.shift(shoulderZ));
        }
    }
    void add(const std::string& n, const std::string& parent, Vec3 p, Vec3 rest = {}, Vec3 neutral = {1e9, 0, 0}) {
        const Quat r = Quat::euler(rad(rest.x), rad(rest.y), rad(rest.z));
        link(n, parent, p, r, neutral.x > 1e8 ? r : Quat::euler(rad(neutral.x), rad(neutral.y), rad(neutral.z)));
    }
    void link(const std::string& n, const std::string& parent, Vec3 p, Quat rest, Quat neutral) {
        Node k;
        k.name = n;
        k.parent = parent.empty() ? 0 : Id(at.at(parent) + 1);
        k.local = {rest, p};
        at[n] = int(nodes.size());
        const Mat4 local = Pose{neutral, p}.matrix();
        world.push_back(k.parent ? world[k.parent - 1] * local : local);
        nodes.push_back(std::move(k));
    }
    std::vector<Mat4> world;                   // postura neutra
    const Mat4& of(const std::string& n) const { return world[size_t(at.at(n))]; }
};

// Construye las piezas de la anatomía.
class Anatomy {
public:
    enum Use : uint8_t { All, Bare, Dressed };
    Anatomy(const Frame& fr, const Body& b, Field& out) : F(fr), B(b), field(out) {
        for (const std::string& n : b.missing) if (fr.at.count(n)) gone_.push_back(uint32_t(fr.at.at(n)));
        torso(); neckAndHead();
        for (const int s : {1, -1}) { arm(s); leg(s); }
    }
private:
    bool gone(int bone) const {
        for (Id i = Id(bone) + 1; i; i = F.nodes[i - 1].parent) if (std::find(gone_.begin(), gone_.end(), i - 1) != gone_.end()) return true;
        return false;
    }
    // Las posiciones se dan en el sistema de "frame" y la pieza se sujeta a "bone".
    void ellipsoid(const std::string& bone, const Mat4& frame, Vec3 c, Vec3 r, double k, Vec3 euler = {}, bool cut = false) {
        const int b = F.at.at(bone);
        if (gone(b)) return;
        const Mat4 local = Pose{Quat::euler(rad(euler.x), rad(euler.y), rad(euler.z)), c}.matrix();
        put(Prim::ellipsoid(frame * local, r, k, b, cut));
    }
    void cone(const std::string& bone, const Mat4& frame, Vec3 a, Vec3 b, double ra, double rb, double k, bool cut = false) {
        const int i = F.at.at(bone);
        if (gone(i)) return;
        put(Prim::cone(frame.point(a), frame.point(b), ra, rb, k, i, cut));
    }
    // Los músculos pequeños marcan la piel pero no la ropa, que cae sobre volúmenes amplios.
    void put(Prim p) { p.use = p.cut ? uint8_t(Bare) : uint8_t(use_); field.add(p); }
    void torso() {
        const Mat4 w;  // sistema del personaje: frente hacia -Y
        const double H = F.H, u = F.u, W = F.chestW, D = F.chestD, big = 0.028 * u;
        const double zc = F.shoulderZ, zh = F.hipZ, span = zc - zh;
        const double zw = zh + span * 0.40;                                   // cintura
        const double zr = zh + span * 0.735, chest = B.get("pecho");
        ellipsoid("cadera", w, {0, 0.004 * H, zh + 0.055 * span}, {F.hipW * 0.985, F.hipD * 0.90, span * 0.27}, big);
        ellipsoid("torso", w, {0, 0.002 * H, zw}, {F.waistW * 0.99, F.waistD * 0.98, span * 0.36}, big * 1.5);
        ellipsoid("torso", w, {0, 0.006 * H, zr + span * 0.03}, {W * 0.90, D * 0.96, span * 0.37}, big * 2.2);
        ellipsoid("torso", w, {0, 0.004 * H, (zr + zw) / 2}, {mix(F.waistW, W, 0.42), mix(F.waistD, D, 0.5), span * 0.30}, big * 2.2);
        ellipsoid("torso", w, {0, 0.012 * H, zr + span * 0.13}, {W * 0.90, D * 0.80, span * 0.22}, big);
        if (F.fat > 0.1) ellipsoid("torso", w, {0, -F.waistD * 0.30, zw - span * 0.06}, {F.waistW * 0.86, F.waistD * (0.72 + 0.25 * std::min(F.fat, 1.5)), span * 0.27}, big);
        const double muscle = 0.55 + 0.9 * F.m;
        for (const int s : {1, -1}) {
            // Hombros y trapecio.
            cone("torso", w, {s * 0.02 * H, 0.012 * H, zc + 0.004 * H}, {s * F.shoulder * 0.86, 0.010 * H, zc - 0.006 * H}, 0.034 * u * mix(1, 0.86, F.f), 0.032 * u * mix(1, 0.86, F.f), big);
            cone("torso", w, {s * F.neckR * 0.45, 0.020 * H, F.neckZ + 0.030 * H}, {s * F.shoulder * 0.72, 0.014 * H, zc + 0.010 * H}, 0.018 * u * muscle, 0.021 * u * muscle, big);
            // Glúteos.
            ellipsoid("cadera", w, {s * F.hipW * 0.46, F.hipD * 0.44, zh - span * 0.045}, {F.hipW * 0.50, F.hipD * 0.60, span * 0.185}, 0.016 * u);
            // Pectoral o pecho femenino.
            const double man = 1 - F.f;
            if (F.kid < 0.6 && man > 0.02) {
                use_ = Bare;
                const double bulk = (0.35 + 0.75 * F.m) * mix(0.75, 1.25, chest / 2) * man;
                // Abanico de fibras del esternón y la clavícula a la axila: borde de abajo marcado, de arriba suave.
                const double r = 0.036 * u, rise = (0.002 + 0.013 * bulk) * u;
                const auto front = [&](double x, double z) { const double a = x / (W * 0.93), c = (z - zr - span * 0.03) / (span * 0.42); return 0.006 * H - D * std::sqrt(std::max(0.0, 1 - a * a - c * c)); };
                const auto fibre = [&](double z0, double x1, double z1) {
                    const double x0 = 0.052 * u;
                    cone("torso", w, {s * x0, front(x0, z0) + r - rise, z0}, {s * x1, front(x1, z1) + r * 1.15 - rise * 0.8, z1}, r, r * 0.95, 0.014 * u);
                };
                fibre(zr - span * 0.005, W * 0.70, zr + span * 0.055);
                fibre(zr + span * 0.060, W * 0.78, zr + span * 0.115);
                fibre(zr + span * 0.125, W * 0.80, zr + span * 0.165);
                use_ = Dressed;
                ellipsoid("torso", w, {s * W * 0.30, -D * 0.36, zr + span * 0.06}, {W * 0.56, D * 0.60 + 0.012 * u * bulk, span * 0.24}, 0.03 * u);
                if (const double big_ = sat((F.m - 0.75) * 20); big_ > 0)   // con mucho músculo la tela sigue el pectoral
                    ellipsoid("torso", w, {s * W * 0.40, -D * mix(0.60, 0.745, big_), zr + span * 0.07}, {W * 0.50, 0.024 * u * bulk * big_ + 0.004 * u, span * 0.165}, 0.030 * u, {4, s * 10.0, s * -17.0});
                use_ = All;
            }
            if (F.f * (1 - F.kid) > 0.05) {
                const double r = 0.056 * u * std::sqrt(0.18 + 0.55 * chest) * F.f * (1 - F.kid) * (1 + 0.18 * F.fat);
                ellipsoid("torso", w, {s * W * 0.46, -D * 0.84 - r * 0.22, zr - span * 0.015}, {r * 1.02, r * 0.92, r * 1.0}, 0.014 * u, {-14, 0, s * 14.0});
                ellipsoid("torso", w, {s * W * 0.44, -D * 0.78, zr + span * 0.085}, {r * 0.8, r * 0.5, r * 1.1}, 0.03 * u, {-24, 0, 0});
            }
            // Dorsal ancho, oblicuos y serratos.
            ellipsoid("torso", w, {s * W * 0.60, D * 0.32, zr + span * 0.02}, {W * mix(0.34, 0.42, F.m), D * 0.52, span * 0.27}, 0.030 * u, {0, s * -14.0, 0});
            ellipsoid("torso", w, {s * W * 0.38, D * 0.66, zr + span * 0.10}, {W * 0.36, 0.030 * u * muscle, span * 0.17}, 0.014 * u, {0, s * 14.0, 0});
            ellipsoid("cadera", w, {s * F.waistW * 0.80, -F.waistD * 0.05, zw - span * 0.13}, {F.waistW * 0.26, F.waistD * 0.62, span * 0.12}, 0.02 * u);
            use_ = Bare;
            if (const double cut = sat((F.def - 0.25) / 0.75); cut > 0.02) {       // sin músculo marcado, el vientre es liso
                const double a = 0.0125 * u * cut;
                for (int row = 0; row < 4; ++row)  // recto abdominal
                    ellipsoid("torso", w, {s * F.waistW * 0.235, -mix(F.waistD * 0.985, mix(F.waistD, D, 0.5) * 0.99, sat((0.165 - 0.112 * row) / 0.17)), zw + span * (0.165 - 0.112 * row)}, {F.waistW * 0.215, a * 2.0, span * (row == 3 ? 0.085 : 0.052)}, 0.0065 * u);
                for (int row = 0; row < 3; ++row)  // serratos
                    ellipsoid("torso", w, {s * W * (0.76 - 0.05 * row), -D * 0.40, zr - span * (0.045 + 0.065 * row)}, {0.032 * u, a * 1.1, span * 0.028}, 0.014 * u, {-20, 0, s * 50.0});
                cone("torso", w, {s * W * 0.16, D * 0.86, zr}, {s * F.waistW * 0.20, F.waistD * 0.86, zw - span * 0.05}, 0.018 * u * F.m + 0.004 * u, 0.020 * u * F.m + 0.004 * u, 0.010 * u);
            }
            use_ = All;
        }
        // Surcos: columna, esternón y ombligo.
        cone("torso", w, {0, D * 1.13, zr + span * 0.12}, {0, F.waistD * 1.10, zw - span * 0.02}, 0.012 * u, 0.012 * u, 0.022 * u, true);
        ellipsoid("torso", w, {0, -F.waistD * (1.03 + 0.05 * std::max(F.fat, 0.0)), zw - span * 0.075}, {0.0055 * u, 0.014 * u, 0.0075 * u}, 0.006 * u, {}, true);
    }
    void neckAndHead() {
        const Mat4 w;
        const double H = F.H, u = F.u, h = F.head;
        const Vec3 c = headCenter(F);
        const Mat4 q = Pose{{}, c}.matrix();
        const auto E = [&](Vec3 p, Vec3 r, double k, Vec3 e = {}, bool cut = false) { ellipsoid("cabeza", q, p * h, r * h, k * h, e, cut); };
        const auto C = [&](Vec3 a, Vec3 b, double ra, double rb, double k, bool cut = false) { cone("cabeza", q, a * h, b * h, ra * h, rb * h, k * h, cut); };
        cone("cuello", w, {0, 0.012 * H, F.neckZ - 0.012 * H}, {0, 0.000 * H, F.atlasZ - 0.02 * h}, F.neckR * 0.98, F.neckR * 0.90, 0.022 * u);
        for (const int s : {1, -1})
            cone("cuello", w, {s * 0.010 * H, -F.neckR * 0.50, F.neckZ - 0.004 * H}, {s * F.neckR * 0.84, F.neckR * 0.30, F.atlasZ - 0.02 * h}, 0.008 * u * (0.7 + F.m), 0.010 * u * (0.7 + F.m), 0.010 * u);
        const double wd = B.get("cara") * mix(1, 1.03, F.kid), jaw = B.get("mandibula") * mix(1, 0.86, F.f) * mix(1, 0.78, F.kid), ch = B.get("menton") * mix(1, 0.88, F.f) * mix(1, 0.8, F.kid);
        const double low = mix(0, 0.045, F.kid), nose = B.get("nariz") * mix(1, 0.9, F.f) * mix(1, 0.62, F.kid), nw = B.get("nariz_ancho") * mix(1, 0.88, F.f);
        const double plump = 1 + 0.10 * std::max(0.0, F.fat) + 0.05 * F.kid;
        const Skin::FaceMap m = map(F, B);
        E({0, 0.055, 0.135}, {0.325 * wd, 0.405, 0.365}, 0.05);
        E({0, -0.075, -0.075 + low * 0.5}, {0.274 * wd * plump, 0.272, 0.335}, 0.07);
        for (const int s : {1, -1}) E({s * 0.135 * wd, -0.170, -0.250 + low}, {0.118 * plump, 0.115, 0.120}, 0.08);   // mejillas
        for (const int s : {1, -1}) {
            C({s * 0.215 * wd * mix(1, jaw, 0.35), 0.035, -0.215 + low}, {s * 0.075, -0.262, -0.405 + low}, 0.072 * jaw, 0.060 * jaw, 0.07);
            E({s * 0.170 * wd, -0.222, -0.112 + low * 0.5}, {0.088 * plump, 0.066, 0.062}, 0.09);
            C({s * 0.045, -0.328, 0.088}, {s * 0.200 * wd, -0.262, 0.092}, 0.032 * mix(1, 0.8, std::max(F.f, F.kid)), 0.030, 0.045);
            E({s * m.eyeX, -0.402, m.eyeZ + 0.004}, {0.078, 0.066, 0.052}, 0.035, {}, true);           // cuenca
            E({s * m.eyeX * 0.99, -0.296, m.eyeZ}, {m.eyeW * 0.60, 0.066, 0.056 * B.get("ojos")}, 0.010);  // globo y párpados
            E({s * 0.036 * nw, -0.372, m.noseZ + 0.012}, {0.026 * nw, 0.034, 0.026}, 0.014);             // aletas
            const double er = B.get("orejas");
            E({s * 0.325 * wd, 0.052, -0.050}, {0.024, 0.062 * er, 0.104 * er}, 0.012, {10, s * 14.0, s * 16.0});
            E({s * 0.350 * wd, 0.040, -0.040}, {0.016, 0.034 * er, 0.062 * er}, 0.012, {10, s * 14.0, s * 16.0}, true);
        }
        E({0, -0.300, -0.420 + low}, {0.072 * ch, 0.056 * mix(1, ch, 0.6), 0.058}, 0.05);
        // Forma de la nariz: punta hacia arriba o abajo, caballete y volumen de la punta.
        const int kind = int(B.get("nariz_forma") + 0.5);
        const double tip = kind == 1 ? 0.022 : kind == 2 ? -0.016 : 0, ball = kind == 3 ? 1.45 : kind == 4 ? 1.12 : kind == 5 ? 0.80 : kind == 1 ? 0.92 : 1, out = kind == 4 ? 0.45 : kind == 5 ? 1.45 : kind == 2 ? 1.15 : 1, thin = kind == 5 ? 0.75 : 1;
        C({0, -0.332, 0.040}, {0, -0.368 - 0.062 * nose * out, m.noseZ + 0.036 + tip}, 0.022 * mix(1, nw, 0.5) * thin, 0.030 * mix(1, nw, 0.5) * thin, 0.022);
        if (kind == 2) E({0, -0.395 - 0.020 * nose, m.noseZ + 0.092}, {0.024 * mix(1, nw, 0.5), 0.030, 0.034}, 0.022);   // caballete
        E({0, -0.375 - 0.058 * nose * out, m.noseZ + 0.028 + tip}, {0.034 * nw * ball * thin, 0.032 * ball, 0.029 * ball}, 0.012);
        // El caballete se apoya en la cara: sin este relleno, de perfil quedaría un hueco detrás.
        C({0, -0.300, 0.020}, {0, -0.318 - 0.046 * nose * out, m.noseZ + 0.044}, 0.022 * mix(1, nw, 0.5) * thin, 0.032 * mix(1, nw, 0.5) * thin, 0.022);
        C({0, -0.300, m.noseZ + 0.030}, {0, -0.352 - 0.040 * nose * out, m.noseZ + 0.028 + tip * 0.7}, 0.032 * mix(1, nw, 0.5) * thin, 0.028 * mix(1, nw, 0.5) * thin, 0.014);
        E({0, -0.312 - 0.018 * nose * out, m.noseZ + 0.078}, {0.027 * mix(1, nw, 0.5) * thin, 0.036 + 0.026 * nose * out, 0.062}, 0.016);
        C({0, -0.322 - 0.020 * nose * out, m.noseZ + 0.064}, {0, -0.362 - 0.056 * nose * out, m.noseZ + 0.040 + tip * 0.9}, 0.030 * mix(1, nw, 0.5) * thin, 0.026 * mix(1, nw, 0.5) * thin, 0.012);
        E({0, -0.292, m.mouthZ + 0.012}, {0.105, 0.078, 0.082}, 0.04);                                      // hocico
        const double lip = B.get("labios");
        const double wide = 1.15 * std::max(0.0, m.mouthW - 0.105);          // las comisuras siguen la curva de la cara
        for (const int s : {1, -1}) {
            C({s * 0.010, -0.366, m.mouthZ + 0.013}, {s * m.mouthW * 0.9, -0.330 + wide, m.mouthZ + 0.003}, 0.013 * lip, 0.005, 0.008);
            C({0, -0.360, m.mouthZ - 0.018 * lip}, {s * m.mouthW * 0.75, -0.332 + wide * 0.7, m.mouthZ - 0.008}, 0.016 * lip, 0.006, 0.010);
        }
        C({-0.09, -0.392, m.mouthZ}, {0.09, -0.392, m.mouthZ}, 0.012, 0.012, 0.006, true);
    }
    void arm(int s) {
        const std::string e = s > 0 ? "_izq" : "_der";
        const Mat4 &a = F.of("brazo" + e), &f = F.of("antebrazo" + e), &h = F.of("mano" + e);
        const double u = F.u, L = F.upper, R = F.biceps, M = F.lower, Q = F.fore, k = mix(0.018, 0.008, F.def) * u;
        const std::string A = "brazo" + e, C = "antebrazo" + e, P = "mano" + e;
        const double pump = 0.75 + 0.5 * F.m;
        // En brazos y piernas: +Z a lo largo del hueso, +Y hacia delante, X hacia fuera (con signo).
        cone(A, a, {0, 0, 0.01 * u}, {0, 0, L}, R * 0.88, R * 0.76, 0.024 * u);
        ellipsoid(A, a, {s * 0.010 * u, 0, L * 0.17}, {R * 0.90 * mix(0.85, 1.08, F.m), R * 1.08, L * 0.33}, k * 1.5, {0, s * 5.0, 0});       // deltoides
        ellipsoid(A, a, {-s * 0.10 * R, R * 0.36, L * 0.56}, {R * 0.70, R * 0.74 * pump, L * 0.31}, k);                        // bíceps
        ellipsoid(A, a, {s * 0.12 * R, -R * 0.36, L * 0.48}, {R * 0.74, R * 0.76 * pump, L * 0.36}, k);                        // tríceps
        const double wrist = Q * 0.60;
        cone(C, f, {0, 0, 0}, {0, 0, M * 0.98}, Q * 0.80, wrist, 0.020 * u);
        ellipsoid(C, f, {s * Q * 0.30, Q * 0.22, M * 0.22}, {Q * 0.68, Q * 0.74, M * 0.30}, k);
        ellipsoid(C, f, {-s * Q * 0.28, -Q * 0.12, M * 0.27}, {Q * 0.66, Q * 0.76, M * 0.32}, k);
        ellipsoid(C, f, {0, -Q * 0.62, 0.002 * u}, {Q * 0.34, Q * 0.34, 0.022 * u}, 0.012 * u);                                // codo
        // Mano: palma hacia -X (izquierda), pulgar hacia +Y.
        const double p = F.palm, t = p * 0.150;
        const double tiny = 0.05 * p;
        ellipsoid(P, h, {0, 0.02 * p, p * 0.50}, {t * 1.02, p * 0.42, p * 0.60}, 0.10 * p);
        ellipsoid(P, h, {0, 0, p * 0.04}, {wrist * 0.80, wrist * 0.98, p * 0.24}, 0.12 * p);
        ellipsoid(P, h, {-s * 0.10 * p, 0.27 * p, p * 0.36}, {t * 1.05, p * 0.17, p * 0.33}, 0.08 * p, {-24, 0, 0});           // eminencia tenar
        ellipsoid(P, h, {-s * 0.07 * p, -0.26 * p, p * 0.40}, {t * 0.95, p * 0.13, p * 0.34}, 0.08 * p);
        for (int i = 0; i < 5; ++i) {
            const std::string n = kFingers[i], b1 = n + "1" + e, b2 = n + "2" + e;
            const double r = p * (i == 0 ? 0.118 : i == 4 ? 0.084 : 0.100) * mix(1, 0.88, F.f), l = F.finger[size_t(i)];
            const double l1 = l * (i ? 0.47 : 0.56), l2 = l - l1;
            cone(b1, F.of(b1), {0, 0, i ? -0.06 * p : 0}, {0, 0, l1}, r * (i ? 1.0 : 1.12), r * 0.93, i ? tiny : 0.09 * p);
            cone(b2, F.of(b2), {0, 0, 0}, {0, 0, l2 - r * 0.8}, r * 0.93, r * 0.74, tiny * 0.6);
        }
    }
    void leg(int s) {
        const std::string e = s > 0 ? "_izq" : "_der", T = "muslo" + e, S = "pantorrilla" + e, P = "pie" + e;
        const Mat4 &t = F.of(T), &c = F.of(S), &p = F.of(P);
        const double u = F.u, L = F.thigh, R = F.thighR, M = F.shin, Q = F.calf, k = mix(0.024, 0.010, F.def) * u;
        const double knee = std::max(R * 0.62, Q * 0.92), pump = 0.8 + 0.4 * F.m;
        cone(T, t, {-s * 0.10 * R, 0, 0.02 * u}, {0, 0, L}, R * 0.90, knee * 0.92, 0.030 * u);
        ellipsoid(T, t, {s * 0.28 * R, 0.22 * R, L * 0.45}, {R * 0.64, R * 0.72 * pump, L * 0.42}, k);       // vasto externo
        ellipsoid(T, t, {-s * 0.22 * R, 0.30 * R, L * 0.64}, {R * 0.50, R * 0.56 * pump, L * 0.27}, k);      // vasto interno
        ellipsoid(T, t, {0, 0.38 * R, L * 0.42}, {R * 0.50, R * 0.58 * pump, L * 0.42}, k);                  // recto femoral
        ellipsoid(T, t, {0, -0.32 * R, L * 0.50}, {R * 0.70, R * 0.62 * pump, L * 0.42}, k);                 // isquiotibiales
        ellipsoid(T, t, {-s * 0.40 * R, -0.05 * R, L * 0.20}, {R * 0.52, R * 0.72, L * 0.26}, 0.024 * u);    // aductores
        ellipsoid(S, c, {0, knee * 0.62, 0}, {knee * 0.50, knee * 0.46, 0.030 * u}, 0.014 * u);              // rótula
        const double shin = Q * 0.52;
        cone(S, c, {0, 0, 0}, {0, 0.02 * Q, M}, knee * 0.86, shin, 0.024 * u);
        ellipsoid(S, c, {-s * 0.26 * Q, -0.34 * Q, M * 0.29}, {Q * 0.60, Q * 0.74 * pump, M * 0.27}, k);     // gemelos
        ellipsoid(S, c, {s * 0.28 * Q, -0.32 * Q, M * 0.26}, {Q * 0.56, Q * 0.70 * pump, M * 0.25}, k);
        ellipsoid(S, c, {s * 0.18 * Q, 0.20 * Q, M * 0.32}, {Q * 0.56, Q * 0.56, M * 0.34}, k);              // tibial
        cone(S, c, {0, -0.40 * Q, M * 0.62}, {0, -0.52 * Q, M * 1.02}, Q * 0.30, Q * 0.22, 0.018 * u);       // tendón de Aquiles
        // Pie: +Y adelante, +Z hacia abajo.
        const double g = F.foot, z = F.ankle, wd = g * mix(0.190, 0.175, F.f);
        ellipsoid(P, p, {0, 0, z * 0.05}, {shin * 1.10, shin * 1.12, z * 0.55}, 0.016 * u);
        for (const int q : {1, -1}) ellipsoid(P, p, {q * shin * 0.92, 0, q == s ? z * 0.10 : -z * 0.02}, {0.009 * u, 0.012 * u, 0.012 * u}, 0.008 * u);
        ellipsoid(P, p, {0, -g * 0.12, z * 0.55}, {wd * 0.70, g * 0.13, z * 0.44}, 0.020 * u);               // talón
        cone(P, p, {0, g * 0.06, z * 0.22}, {-s * wd * 0.10, g * 0.42, z * 0.66}, wd * 0.62, wd * 0.36, 0.022 * u);
        ellipsoid(P, p, {s * wd * 0.18, g * 0.22, z * 0.70}, {wd * 0.66, g * 0.30, z * 0.29}, 0.018 * u);
        ellipsoid(P, p, {0, g * 0.46, z * 0.74}, {wd * 1.02, g * 0.12, z * 0.25}, 0.016 * u);                // metatarso
        use_ = Bare;
        for (int i = 0; i < 5; ++i) {  // dedos, del gordo al pequeño
            const double x = -s * wd * (0.72 - 0.37 * i), y = g * (0.535 - 0.020 * i * i * 0.55), r = g * (i ? 0.034 - 0.002 * i : 0.048);
            cone(P, p, {x, y, z * 0.98 - r}, {x * 1.04, y + g * (i ? 0.085 : 0.115), z * 0.99 - r * 0.92}, r, r * 0.88, 0.006 * u);
        }
        use_ = Dressed;
        ellipsoid(P, p, {-s * wd * 0.28, g * 0.52, z * 0.64}, {wd * 0.92, g * 0.20, z * 0.38}, 0.02 * u);   // puntera
        use_ = All;
    }
public:
    static Vec3 headCenter(const Frame& F) { return {0, -0.004 * F.H - 0.03 * F.head, F.H - F.head * 0.5}; }
    static Skin::FaceMap map(const Frame& F, const Body& B) {
        Skin::FaceMap m;
        const double low = 0.045 * F.kid;
        m.center = headCenter(F);
        m.unit = F.head;
        m.eyeX = 0.137 * B.get("ojos_sep"); m.eyeZ = -0.005 - 0.035 * F.kid;
        m.eyeW = 0.0635 * B.get("ojos") * mix(1, 1.22, F.kid) * mix(1, 1.14, F.f);
        m.browZ = m.eyeZ + 0.072 + 0.018 * std::max(F.f, F.kid);
        m.noseZ = m.eyeZ - 0.185 + low * 0.5;
        m.noseW = 0.036 * B.get("nariz_ancho");
        m.mouthZ = -0.300 + low * 0.7;
        m.mouthW = 0.105 * B.get("boca_ancho");
        return m;
    }
private:
    const Frame& F;
    const Body& B;
    Field& field;
    std::vector<uint32_t> gone_;
    Use use_ = All;
};

// Prenda: la piel separada un grosor, recortada a los tramos que cubre, más
// piezas propias (hombreras, falda, mechones) y recortes (escote).
struct Garment {
    Field own;                       // piezas propias
    std::vector<int> cover;          // hueso -> tramo, o -1
    std::vector<std::pair<double, double>> span;
    double thick = 0.006, fold = 0, foldSize = 0.05;
    double skirtFrom = 0, skirtTo = 0, skirtFlare = 1, skirtWave = 0;   // falda en metros bajo la cadera
    bool skirt = false, any = false, covers = false;                    // covers: sombrero, aplasta el pelo
    double cell = 1;
    double lift = 0;                 // separación de las prendas de tronco que lleva debajo
    double collar = -1;              // escote redondo alrededor del cuello: altura en largos de cuello, o -1
};
Garment readGarment(const Json& j, const Frame& F, double wide) {
    Garment g;
    g.cover.assign(F.nodes.size(), -1);
    if (j.boolean("off", false)) return g;             // quitada por ahora: conserva su sitio en la lista
    g.thick = std::clamp(j.number("thick", 0.006), -0.02, 0.2) * F.u;
    g.fold = std::clamp(j.number("fold", 0), 0.0, 0.05) * F.u;
    g.foldSize = std::clamp(j.number("foldSize", 0.05), 0.005, 1.0) * F.u;
    g.covers = j.boolean("covers", false);
    g.cell = std::clamp(j.number("detail", 1), 0.4, 2.0);
    const auto bones = [&](const std::string& n) {  // "brazo" = los dos lados
        std::vector<int> v;
        for (const char* e : {"", "_izq", "_der"}) if (const auto i = F.at.find(n + e); i != F.at.end()) v.push_back(i->second);
        if (v.empty()) bad(tr("la prenda usa un hueso desconocido: ") + n);
        return v;
    };
    if (!j["cover"].isNull())
        for (const Json& c : j["cover"].items()) {
            const auto& a = c.items();
            if (a.size() != 3) bad(tr("un tramo necesita hueso, inicio y final"));
            for (const int b : bones(a[0].string())) { g.cover[size_t(b)] = int(g.span.size()); g.any = true; }
            g.span.push_back({a[1].number(), a[2].number()});
        }
    // Una prenda con mangas que llega al cuello lo rodea con un escote inclinado, más bajo por delante.
    {
        const auto spanOf = [&](const char* n) { const int k = g.cover[size_t(F.at.at(n))]; return k < 0 ? std::pair<double, double>{0, -9} : g.span[size_t(k)]; };
        const double top = spanOf("torso").second, neck = spanOf("cuello").second;
        if (top >= 1.0 && top <= 1.1 && neck > 0 && neck < 1.2 && spanOf("brazo_izq").second > 0) g.collar = neck;
    }
    // "add" suma, "cut" recorta lo anterior y "over" suma después de recortar (flequillos).
    for (const char* step : {"add", "cut", "over"}) {
        const bool cut = step[0] == 'c', late = step[0] == 'o';
        const auto put = [&](Prim q) { q.late = late; g.own.add(q); };
        const Json& list = j[step];
        if (list.isNull()) continue;
        for (const Json& p : list.items()) {
            const std::string bone = p["bone"].string(), shape = p.string("shape", "ellipsoid");
            const bool ofHead = bone == "cabeza" || bone.rfind("pelo", 0) == 0;
            const double unit = ofHead ? F.head : F.u;
            for (const int b : bones(bone)) {
                const std::string& name = F.nodes[size_t(b)].name;
                const bool right = name.size() > 4 && !name.compare(name.size() - 4, 4, "_der");
                const std::string side = p.string("side", "");
                if (!side.empty() && (side == "der") != right) continue;
                // Se escribe para el lado izquierdo; el derecho es su reflejo. "both" duplica en las piezas centrales.
                const bool pair = p.boolean("both", false);
                for (int k = 0; k < (pair ? 2 : 1); ++k) {
                    const double s = right || k ? -1 : 1;
                    Mat4 at = F.world[size_t(b)];
                    if (bone == "cabeza") at = Pose{{}, Anatomy::headCenter(F)}.matrix();
                    Vec3 c = vec(p["pos"]) * unit, e = vec(p["euler"]);
                    // Lo del centro de la cara (cristales, bigotes) no se mueve: los ojos tampoco.
                    const auto broadAt = [&](double x, double r) { return bone == "cabeza" ? 1 + (wide - 1) * std::clamp(((std::fabs(x) + r) / unit - 0.20) / 0.10, 0.0, 1.0) : 1.0; };
                    const double broad = broadAt(c.x, vec(p["dims"], {0.05, 0.05, 0.05}).x * unit);
                    c.x *= s * broad;
                    const Mat4 m = at * Pose{Quat::euler(rad(e.x), rad(e.y) * s, rad(e.z) * s), c}.matrix();
                    const double soft = std::clamp(p.number("soft", 0.01), 0.0005, 0.5) * unit;
                    Vec3 d = vec(p["dims"], {0.05, 0.05, 0.05}) * unit;
                    if (!(d.x > 0 && d.y > 0 && d.z > 0)) bad(tr("medida no válida en una prenda"));
                    if (shape != "cone") d.x *= broad;
                    if (shape == "ellipsoid") put(Prim::ellipsoid(m, d, soft, b, cut));
                    else if (shape == "box") put(Prim::box(m, d, std::clamp(p.number("round", 0.1), 0.0, 1.0) * std::min({d.x, d.y, d.z}), soft, b, cut));
                    else if (shape == "cone") {
                        Vec3 q = vec(p["to"]) * unit;
                        q.x *= s * broadAt(q.x, d.y);
                        put(Prim::cone(at.point(c), at.point(q), d.x, d.y, soft, b, cut));
                    } else bad(tr("forma de prenda desconocida: ") + shape);
                }
            }
        }
    }
    const Json& s = j["skirt"];
    if (!s.isNull()) {
        g.skirt = true;
        const double leg = F.thigh + F.shin;
        g.skirtFrom = std::clamp(s.number("from", 0.1), -0.5, 1.0) * leg;
        g.skirtTo = std::clamp(s.number("to", 0.5), 0.02, 1.02) * leg;
        g.skirtFlare = std::clamp(s.number("flare", 1.3), 0.7, 4.0);
        g.skirtWave = std::clamp(s.number("wave", 0.0), 0.0, 0.12) * F.u;
    }
    g.own.finish();
    return g;
}

struct Builder {
    const Frame F;
    Field all, body;                             // todas las piezas; solo la piel
    Skin skin;
    std::vector<std::vector<uint32_t>> byBone;   // piezas de cada hueso
    explicit Builder(const Body& b) : F(b) {
        Anatomy(F, b, all);
        for (const Prim& p : all.prims()) if (p.use != Anatomy::Dressed) body.add(p);
        body.finish();
        for (size_t i = 0; i < F.nodes.size(); ++i) skin.bones.push_back({F.nodes[i].name, F.world[i], F.world[i].rigidInverse(), length(int(i))});
        {
            const double span = F.shoulderZ - F.hipZ, zr = F.hipZ + span * 0.735;
            Skin::Trunk& t = skin.trunk;
            t = {F.chestW, F.chestD, F.waistW, F.hipW, F.hipZ, F.hipZ + span * 0.40, zr, F.shoulderZ, F.m, F.def, F.f < 0.5, b.get("edad") >= 18, {F.chestW * 0.55, 0, zr - span * 0.012}};
        }
        skin.hipZ = F.hipZ; skin.neckZ = F.neckZ; skin.unit = F.u; skin.neckR = F.neckR; skin.neckLong = F.atlasZ - F.neckZ; skin.tall = F.H;
        skin.face = Anatomy::map(F, b);
        if (skin.trunk.man && skin.trunk.adult) { skin.face.nipple = skin.trunk.nipple; skin.face.nippleR = 0.0115 * F.u; skin.face.chestW = F.chestW; skin.face.ribZ = skin.trunk.ribZ; skin.face.span = F.shoulderZ - F.hipZ; skin.face.muscle = F.m; }
        skin.jawAxis = skin.face.center + Vec3{0, 0.02, -0.14} * F.head;
    }
    double along(int bone, const Vec3& p) const {  // 0 en la articulación, 1 en la siguiente
        const std::string& n = F.nodes[size_t(bone)].name;
        if (n == "cadera" || n == "torso") return (p.z - F.hipZ) / (F.neckZ - F.hipZ);
        const Vec3 q = skin.bones[size_t(bone)].inverse.point(p);
        const double L = n.rfind("brazo", 0) == 0 ? F.upper : n.rfind("antebrazo", 0) == 0 ? F.lower : n.rfind("mano", 0) == 0 ? F.palm : n.rfind("muslo", 0) == 0 ? F.thigh
                         : n.rfind("pantorrilla", 0) == 0 ? F.shin : n.rfind("pie", 0) == 0 ? F.ankle : n == "cuello" ? F.atlasZ - F.neckZ : n == "cabeza" ? F.head : F.hand * 0.2;
        return q.z / L;
    }
    bool ringed(int bone) const { return bone == F.at.at("torso") || bone == F.at.at("cuello"); }
    double length(int bone) const { const std::string& n = F.nodes[size_t(bone)].name;
        return n == "cadera" || n == "torso" ? F.neckZ - F.hipZ : n.rfind("muslo", 0) == 0 ? F.thigh : n.rfind("pantorrilla", 0) == 0 ? F.shin : n.rfind("brazo", 0) == 0 ? F.upper : n.rfind("antebrazo", 0) == 0 ? F.lower : F.palm; }
    // Altura del borde del escote en un punto: rodea el cuello, baja por delante y sube hacia los hombros.
    double collarZ(const Garment& g, const Vec3& p) const { return skin.collarZ(g.collar, p); }
    // La tela se apoya en los hombros y cuelga suelta más abajo.
    double looseness(const Vec3& p) const { const double t = sat((F.shoulderZ + 0.015 * F.H - p.z) / (0.19 * F.H)); return mix(0.24, 1, t * t * (3 - 2 * t)); }
    double depth(const Garment& g, const Vec3& p) const { return g.lift + g.thick * (g.thick > 0.0075 * F.u ? looseness(p) : 1); }
    // Campo de una prenda en un punto.
    double wearAt(const Garment& g, const Field& covered, const std::vector<uint32_t>* near1, const std::vector<uint32_t>* near2, const Vec3& p) const {
        double d = 1e9;
        if (g.any) {
            int who = -1;
            d = covered.eval(p, near1, &who) - depth(g, p);
            if (g.fold > 0 && who >= 0) {
                const Vec3 q = p * (1 / g.foldSize);
                const double n = noise3({q.x * 0.55 + q.z * 0.5 + 7, q.y * 0.55, q.z * 0.9 - q.x * 0.3});
                d -= g.fold * (1 - 2.0 * std::fabs(n));      // pliegues: crestas del ruido
            }
            if (who >= 0 && g.cover[size_t(who)] >= 0) {
                const auto& s = g.span[size_t(g.cover[size_t(who)])];
                const double t = along(who, p), L = length(who);
                // Borde algo redondeado: en arista viva, el bajo saldría dentado.
                const double end = g.collar < 0 ? std::max(s.first - t, t - s.second) * L : std::max(std::max(s.first - t, ringed(who) ? -9.0 : t - s.second) * L, p.z - collarZ(g, p)), r = std::min(0.007 * F.u, std::fabs(g.thick) * 0.6), h = std::max(r - std::fabs(d - end), 0.0);
                d = std::max(d, end) + h * h / (4 * r);
            }
        }
        if (g.skirt) {
            const double thick = g.thick + g.lift, z = F.hipZ - p.z, t = (z - g.skirtFrom) / (g.skirtTo - g.skirtFrom);
            const double wide = mix(1, g.skirtFlare, sat(t)), top = z < 0 ? sat(-z / (0.40 * (F.shoulderZ - F.hipZ))) : 0;
            const double splay = z > 0 ? z * 0.13 : 0;  // en postura neutra las piernas están abiertas
            const double a = mix(F.hipW * 1.03, F.waistW, top) * wide + thick + splay, b = mix(F.hipD * 1.12, F.waistD, top) * wide + thick;
            const double x = p.x / a, y = (p.y - 0.004 * F.H) / b, r = std::sqrt(x * x + y * y);
            double shell = (r - 1) * std::min(a, b);
            if (g.skirtWave > 0 && t > 0) shell -= g.skirtWave * sat(t) * det::sin(det::atan2(y, x) * 11 + 1);
            d = std::min(d, std::max({shell, g.skirtFrom - z, z - g.skirtTo}));
        }
        return g.own.empty() ? d : g.own.over(d, p, near2);
    }
    bool sleeveless(const Garment& g) const { return g.any && !g.own.empty() && g.cover[size_t(F.at.at("torso"))] >= 0 && g.cover[size_t(F.at.at("brazo_izq"))] < 0; }
    void weights(size_t from, const Garment* g) {
        const size_t n = F.nodes.size();
        const bool bare = g && sleeveless(*g);
        const size_t total = skin.pos.size(), step = 1024;
        skin.bone.resize(total); skin.weight.resize(total); skin.jaw.resize(total);
        parallel((total - from + step - 1) / step, [&](size_t part) {
        std::vector<double> best(n);
        for (size_t v = from + part * step; v < std::min(total, from + (part + 1) * step); ++v) {
            const Vec3& p = skin.pos[v];
            std::fill(best.begin(), best.end(), 1e9);
            body.perBone(p, best);
            if (g) g->own.perBone(p, best);
            // Una prenda sin mangas no se arruga con los brazos: la sisa queda en el tronco.
            if (bare) for (const char* a : {"brazo_izq", "brazo_der"}) best[size_t(F.at.at(a))] = 1e9;
            double least = 1e9;
            for (const double d : best) least = std::min(least, d);
            struct W { double w; size_t b; };
            W top[4] = {{0, 0}, {0, 0}, {0, 0}, {0, 0}};
            const double leg = F.hipZ - p.z;
            const bool onSkirt = g && g->skirt && leg > g->skirtFrom && least > g->thick * 1.6;
            for (size_t b = 0; b < n; ++b) {
                const std::string& name = F.nodes[b].name;
                const bool digit = name.size() > 5 && (name[name.size() - 5] == '1' || name[name.size() - 5] == '2');
                const double reach = digit ? 0.10 * F.palm : name[0] == 'm' && name.rfind("mano", 0) == 0 ? 0.014 * F.u : name == "cabeza" ? 0.03 * F.u : name == "torso" || name == "cadera" ? 0.055 * F.u : 0.040 * F.u;
                double w = sat(1 - (best[b] - least) / reach);
                w *= w;
                if (onSkirt) {  // la falda sigue a los dos muslos a la vez
                    const double down = sat(leg / (F.thigh * 0.55)), side = sat(0.5 + p.x / (2.4 * F.hipX));
                    w = name == "cadera" ? 1 - 0.92 * down : name == "muslo_izq" ? 0.92 * down * side : name == "muslo_der" ? 0.92 * down * (1 - side) : 0;
                }
                if (w <= 0) continue;
                for (int k = 0; k < 4; ++k) if (w > top[k].w) { for (int q = 3; q > k; --q) top[q] = top[q - 1]; top[k] = {w, b}; break; }
            }
            const double sum = top[0].w + top[1].w + top[2].w + top[3].w;
            std::array<uint8_t, 4> id{};
            std::array<float, 4> w{};
            for (size_t k = 0; k < 4; ++k) { id[k] = uint8_t(top[k].b); w[k] = float(top[k].w / sum); }
            skin.bone[v] = id;
            skin.weight[v] = w;
            skin.jaw[v] = F.nodes[id[0]].name == "cabeza" ? jawAt(p) : 0.f;
        }
        });
    }
    float jawAt(const Vec3& p) const {
        const Vec3 q = (p - skin.face.center) * (1 / F.head);
        const double down = sat((skin.face.mouthZ - 0.002 - q.z) / 0.030) * sat((0.10 - q.y) / 0.14);
        return float(down * down * (3 - 2 * down));
    }
    // Piezas rígidas de un accesorio (gafas, aretes, garfio): sujetas a un hueso y
    // apoyadas en la piel del personaje, sea cual sea su tamaño.
    // around: distancia a la ropa que lleva debajo, para lo que se apoya en ella (una placa, una funda).
    void addParts(const Body& b, int wear, const Json& list, const std::function<double(const Vec3&)>& around) {
        int index = -1;
        for (const Json& p : list.items()) {
            ++index;
            const std::string bone = p["bone"].string(), side = p.string("side", "");
            const bool head = bone == "cabeza", pair = p.boolean("both", false);
            const double unit = head ? F.head : F.u;
            bool any = false;
            const size_t t0 = skin.idx.size() / 3;
            for (const int s : {1, -1}) {
                std::string name = bone;
                if (!F.at.count(name)) name += s > 0 ? "_izq" : "_der";
                const auto it = F.at.find(name);
                if (it == F.at.end()) bad(tr("el accesorio usa un hueso desconocido: ") + bone);
                if (name == bone ? (s < 0 && !pair && side != "der") || (s > 0 && side == "der") : !side.empty() && (side == "der") != (s < 0)) continue;
                bool gone = false;
                for (Id i = Id(it->second) + 1; i; i = F.nodes[i - 1].parent) gone |= std::find(b.missing.begin(), b.missing.end(), F.nodes[i - 1].name) != b.missing.end();
                if (gone) continue;
                any = true;
                const Mat4 at = head ? Pose{{}, skin.face.center}.matrix() : F.world[size_t(it->second)];
                Vec3 c = vec(p["pos"]) * unit;
                c.x *= s;
                if (p.boolean("end", false)) c.z += length(it->second);
                if (const std::string a = p.string("anchor", ""); !a.empty()) {
                    const Skin::FaceMap& f = skin.face;
                    const double er = b.get("orejas"), wd = b.get("cara");
                    const Vec3 q = a == "ojo" ? Vec3{s * f.eyeX, 0, f.eyeZ} : a == "ceja" ? Vec3{s * (f.eyeX + 0.06), 0, f.browZ} : a == "nariz" ? Vec3{0, 0, f.noseZ} : a == "aleta" ? Vec3{s * f.noseW, 0, f.noseZ + 0.012}
                                 : a == "labio" ? Vec3{0, 0, f.mouthZ - 0.030} : a == "lobulo" ? Vec3{s * 0.327 * wd, 0.045, -0.050 - 0.098 * er} : a == "helix" ? Vec3{s * 0.340 * wd, 0.075, -0.050 + 0.080 * er} : Vec3{1e9, 0, 0};
                    if (q.x > 1e8) bad(tr("punto de apoyo desconocido: ") + a);
                    c = c + q * F.head;
                }
                Vec3 dims = vec(p["dims"], {0.05, 0.05, 0.05}) * unit;
                if (p.string("length", "") == "suelo") dims.z = name.rfind("muslo", 0) == 0 ? F.shin + F.ankle : F.ankle;
                if (!p["snap"].isNull()) {  // baja hasta tocar la piel en la dirección contraria
                    Vec3 d = normalized(vec(p["snap"]));
                    d.x *= s;
                    const Vec3 base = c;
                    const bool worn = p.boolean("onClothes", false);
                    const auto touch = [&](double t) { const Vec3 q = at.point(base + d * t); return worn ? std::min(body.eval(q), around(q)) : body.eval(q); };
                    // Desde el tronco se empieza cerca: más lejos están las manos.
                    double away = (bone == "torso" || bone == "cadera" ? 0.24 : 0.6) * unit;
                    for (double e; away > -0.6 * unit && (e = touch(away)) > 0.0002 * unit;) away -= std::clamp(0.5 * e, 0.0008 * unit, 0.02 * unit);
                    c = base + d * (away + p.number("lift", 0) * unit);
                }
                const Vec3 e = vec(p["euler"]);
                const Mat4 m = at * Pose{Quat::euler(rad(e.x), rad(e.y) * s, rad(e.z) * s), c}.matrix();
                const std::string shape = p.string("shape", "sphere");
                static const std::pair<const char*, ShapeType> kinds[] = {{"box", ShapeType::Box}, {"sphere", ShapeType::Sphere}, {"cylinder", ShapeType::Cylinder}, {"capsule", ShapeType::Capsule}, {"torus", ShapeType::Torus}, {"blade", ShapeType::Blade}, {"prism", ShapeType::Prism}, {"slab", ShapeType::Slab}};
                ShapeType kind = ShapeType::None;
                for (const auto& k : kinds) if (shape == k.first) kind = k.second;
                if (kind == ShapeType::None || !(dims.x > 0 && dims.y >= 0 && dims.z >= 0)) bad(tr("pieza de accesorio no válida: ") + shape);
                Shape form{kind, dims, int(std::clamp(p.number("segments", 24), 3.0, 96.0))};
                if (kind == ShapeType::Slab) {  // placa plana de contorno libre [x, z, ...]: un ala, una oreja
                    const auto& o = p["outline"].items();
                    if (o.size() < 6 || o.size() % 2 || o.size() > 800) bad(tr("contorno de accesorio no válido"));
                    Contours cs(1);
                    for (size_t k = 0; k < o.size(); k += 2) {
                        if (!(std::fabs(o[k].number()) <= 10 && std::fabs(o[k + 1].number()) <= 10)) bad(tr("contorno de accesorio no válido"));
                        cs[0].push_back({o[k].number() * s, o[k + 1].number()});     // la escala la ponen las medidas
                    }
                    form.outline = std::make_shared<const Contours>(std::move(cs));
                }
                const Mesh mesh = buildMesh(form);
                const uint32_t v0 = uint32_t(skin.pos.size());
                for (size_t v = 0; v < mesh.pos.size(); ++v) {
                    skin.pos.push_back(m.point(mesh.pos[v]));
                    skin.nrm.push_back(m.rotate(mesh.nrm[v]));
                    skin.bone.push_back({uint8_t(it->second), 0, 0, 0});
                    skin.weight.push_back({1, 0, 0, 0});
                    skin.jaw.push_back(head && p.boolean("jaw", false) ? jawAt(m.translation()) : 0.f);
                }
                for (const uint32_t q : mesh.idx) skin.idx.push_back(q + v0);
                skin.owner.insert(skin.owner.end(), mesh.idx.size() / 3, uint8_t(it->second));
            }
            if (any) skin.layers.push_back({t0, skin.idx.size() / 3 - t0, wear, index});
        }
    }
    template <class Fn>
    void surface(const Fn& f, const Chunk& c, const std::function<bool(const Vec3&)>& skip) { netSurface(f, c, skip, skin.pos, skin.nrm, skin.idx); }

    void closeLayer(size_t firstTri, size_t firstVertex, int wear, const Garment* g) {
        weights(firstVertex, g);
        for (size_t t = firstTri; t < skin.idx.size() / 3; ++t) {
            // Dueño: el hueso con más peso entre los tres vértices.
            double w[3];
            for (size_t k = 0; k < 3; ++k) w[k] = double(skin.weight[skin.idx[t * 3 + k]][0]);
            const size_t k = w[0] >= w[1] && w[0] >= w[2] ? 0 : w[1] >= w[2] ? 1 : 2;
            skin.owner.push_back(skin.bone[skin.idx[t * 3 + k]][0]);
        }
        skin.layers.push_back({firstTri, skin.idx.size() / 3 - firstTri, wear});
    }
    double rough = 1;                                // tamaño de celda respecto al normal
    void run(const Body& b) {
        const double u = F.u, h = F.head;
        std::vector<Chunk> fine;
        const auto gone = [&](const std::string& n) {
            for (Id i = Id(F.at.at(n)) + 1; i; i = F.nodes[i - 1].parent) if (std::find(b.missing.begin(), b.missing.end(), F.nodes[i - 1].name) != b.missing.end()) return true;
            return false;
        };
        const Vec3 hc = skin.face.center;
        if (!gone("cabeza")) fine.push_back({Pose{{}, hc}.matrix(), {-0.44 * h, -0.56 * h, -0.53 * h}, {0.44 * h, 0.54 * h, 0.56 * h}, h * 0.0165 * rough});
        const double p = F.palm;
        for (const char* e : {"_izq", "_der"}) {
            if (!gone(std::string("mano") + e)) fine.push_back({F.of(std::string("mano") + e), {-0.62 * p, -0.85 * p, 0.02 * p}, {0.62 * p, 1.10 * p, 2.25 * p}, p * 0.034 * rough});
            if (!gone(std::string("pie") + e)) fine.push_back({F.of(std::string("pie") + e), {-0.22 * F.foot, -0.33 * F.foot, -0.2 * F.ankle}, {0.22 * F.foot, 0.75 * F.foot, 1.15 * F.ankle}, F.foot * 0.019 * rough});
        }
        // Zona amplia; las finas la sustituyen con un pequeño solape.
        const double reach = F.shoulder + (F.upper + F.lower) * 0.80 + 0.06 * u;
        const double coarse = 0.0095 * u * rough;
        const double deep = std::max({F.chestD, F.waistD, F.hipD}) + 0.14 * u;
        Chunk wide{Mat4{}, {-reach, -deep, 0}, {reach, deep, F.H}, coarse};
        const auto inFine = [&](const Vec3& q) {
            for (const Chunk& c : fine) if (c.contains(q, coarse * 1.8)) return true;
            return false;
        };
        const FieldView whole(body);
        surface(whole, wide, inFine);
        for (const Chunk& c : fine) surface(whole, c, nullptr);
        const size_t bodyTris = skin.idx.size() / 3, bodyVerts = skin.pos.size();
        skin.skinVertices = bodyVerts;

        // Las prendas se calculan aparte para poder quitar la piel que tapan.
        struct Layer { std::vector<Vec3> pos, nrm; std::vector<uint32_t> idx; Garment g; Field covered; };
        std::vector<Layer> layers(b.wear.size());
        // Una prenda de tronco va siempre por fuera de las que tiene debajo, aunque sea más fina.
        std::vector<double> thick(b.wear.size()), lift(b.wear.size(), 0);
        double most = 0;
        int beneath = 0;
        for (size_t i = 0; i < b.wear.size(); ++i) {
            const Garment g = readGarment(b.wear[i], F, 1);
            thick[i] = g.thick;
            const int k = g.any ? g.cover[size_t(F.at.at("torso"))] : -1;
            if (k < 0 || g.thick <= 0 || g.span[size_t(k)].second < 0.9 || g.span[size_t(k)].first > 0.9) continue;
            lift[i] = 0.0045 * u * std::min(beneath, 4);
            thick[i] = most = std::max(most, g.thick);
            ++beneath;
        }
        const auto work = [&](size_t i) {
            Layer& L = layers[i];
            L.g = readGarment(b.wear[i], F, headWide(b));
            L.g.thick = thick[i]; L.g.lift = lift[i];
            const bool tight = L.g.thick < 0.0055 * u;
            for (Prim q : all.prims()) {
                if (L.g.cover[size_t(q.bone)] < 0 || (tight ? q.use == Anatomy::Dressed : q.use == Anatomy::Bare)) continue;
                if (!tight) q.soft *= 1.7;
                L.covered.add(q);
            }
            L.covered.finish();
            const GarmentView view{*this, L.g, L.covered};
            if (!L.g.any && L.g.own.empty() && !L.g.skirt) return;   // solo piezas rígidas
            const std::string part = b.wear[i].string("area", "cuerpo");
            const std::function<bool(const Vec3&)> none;
            if (part == "cabeza") netSurface(view, Chunk{Pose{{}, hc}.matrix(), {-1.0 * h, -0.9 * h, -2.6 * h}, {1.0 * h, 1.5 * h, 1.4 * h}, h * 0.024 * rough * L.g.cell}, none, L.pos, L.nrm, L.idx);
            else if (part == "manos" || part == "pies")
                for (const char* e : {"_izq", "_der"}) {
                    const std::string n = (part == "manos" ? "mano" : "pie") + std::string(e);
                    if (gone(n)) continue;
                    netSurface(view, part == "manos" ? Chunk{F.of(n), {-0.8 * p, -1.0 * p, -1.8 * p}, {0.8 * p, 1.2 * p, 2.4 * p}, p * 0.045 * rough * L.g.cell}
                                                     : Chunk{F.of(n), {-0.55 * F.foot, -0.65 * F.foot, -F.shin * 1.02}, {0.55 * F.foot, 0.82 * F.foot, 1.4 * F.ankle}, F.foot * 0.024 * rough * L.g.cell}, none, L.pos, L.nrm, L.idx);
                }
            else {
                const double side = L.g.skirt ? std::max(reach, F.hipW * L.g.skirtFlare + 0.1 * u) : reach, dp = L.g.skirt ? std::max(deep, F.hipD * 1.2 * L.g.skirtFlare + 0.1 * u) : deep + 0.06 * u;
                netSurface(view, Chunk{Mat4{}, {-side, -dp, 0}, {side, dp, F.H + 0.12 * u}, 0.0095 * u * rough * L.g.cell}, none, L.pos, L.nrm, L.idx);
            }
        };
        parallel(layers.size(), work);

        // Se quita lo que tapa una prenda exterior, con holgura: así un músculo
        // o la cota de malla no asoman al doblarse.
        std::vector<char> hidden(bodyVerts, 0);
        std::vector<std::vector<char>> under(layers.size());
        for (size_t i = 0; i < layers.size(); ++i) under[i].assign(layers[i].pos.size(), 0);
        for (size_t i = 0; i < layers.size(); ++i) {
            const Layer& L = layers[i];
            const Cover cover{*this, L.g, L.covered};
            Vec3 lo{1e9, 1e9, 1e9}, hi{-1e9, -1e9, -1e9};
            for (const Vec3& q : L.pos) { lo = {std::min(lo.x, q.x), std::min(lo.y, q.y), std::min(lo.z, q.z)}; hi = {std::max(hi.x, q.x), std::max(hi.y, q.y), std::max(hi.z, q.z)}; }
            const double pad = 0.02 * u;
            const auto sweep = [&](const std::vector<Vec3>& pts, size_t count, std::vector<char>& gone_) {
                parallel((count + 1023) / 1024, [&](size_t part) { for (size_t v = part * 1024; v < std::min(count, (part + 1) * 1024); ++v) {
                    const Vec3& q = pts[v];
                    if (gone_[v] || q.x < lo.x - pad || q.x > hi.x + pad || q.y < lo.y - pad || q.y > hi.y + pad || q.z < lo.z || q.z > hi.z) continue;
                    gone_[v] = cover.hides(q, &pts != &skin.pos);
                } });
            };
            sweep(skin.pos, bodyVerts, hidden);
            for (size_t j = 0; j < i; ++j) sweep(layers[j].pos, layers[j].pos.size(), under[j]);
        }
        const auto trim = [](std::vector<uint32_t>& idx, size_t count, const std::vector<char>& gone_) {
            std::vector<uint32_t> keep;
            for (size_t t = 0; t < count; t += 3) if (!(gone_[idx[t]] && gone_[idx[t + 1]] && gone_[idx[t + 2]])) keep.insert(keep.end(), {idx[t], idx[t + 1], idx[t + 2]});
            idx = std::move(keep);
        };
        trim(skin.idx, bodyTris * 3, hidden);
        for (size_t i = 0; i < layers.size(); ++i) trim(layers[i].idx, layers[i].idx.size(), under[i]);
        closeLayer(0, 0, -1, nullptr);
        for (size_t i = 0; i < layers.size(); ++i) {
            const Layer& L = layers[i];
            const size_t t0 = skin.idx.size() / 3, v0 = skin.pos.size();
            if (!L.idx.empty()) {                          // vacía si otra prenda la tapa del todo
                skin.pos.insert(skin.pos.end(), L.pos.begin(), L.pos.end());
                skin.nrm.insert(skin.nrm.end(), L.nrm.begin(), L.nrm.end());
                for (const uint32_t q : L.idx) skin.idx.push_back(q + uint32_t(v0));
                closeLayer(t0, v0, int(i), &L.g);
            }
            if (!b.wear[i]["parts"].isNull() && !b.wear[i].boolean("off", false)) addParts(b, int(i), b.wear[i]["parts"], [&](const Vec3& q) {
                double e = 1e9;
                for (size_t j = 0; j <= i; ++j) if (layers[j].g.any) e = std::min(e, wearAt(layers[j].g, layers[j].covered, nullptr, nullptr, q));
                return e;
            });
        }
    }
    struct Cover {
        const Builder& b; const Garment& g; const Field& covered;
        // under: p es de otra prenda; así un sombrero también tapa el pelo que lo roza.
        bool hides(const Vec3& p, bool under) const {
            const double u = b.F.u, slack = 0.024 * u;
            // Sin mangas no tapa el hombro: al bajar el brazo se vería el hueco.
            if (under && b.sleeveless(g) && std::fabs(p.x) > b.F.shoulder * 0.55 && p.z > b.F.shoulderZ - 0.10 * u) return false;
            if (b.wearAt(g, covered, nullptr, nullptr, p) < -std::min(0.003 * u, std::fabs(g.thick) * 0.6)) return true;
            for (const Prim& q : g.own.prims()) if (q.cut && q.dist(p) < slack) return false;
            if (under && g.covers && g.own.eval(p) < slack) return true;
            if (g.any) {
                int who = -1;
                const double d = covered.eval(p, nullptr, &who) - b.depth(g, p);
                if (d < slack && who >= 0 && g.cover[size_t(who)] >= 0) {
                    const auto& s = g.span[size_t(g.cover[size_t(who)])];
                    const double t = b.along(who, p), e = 0.010 * u / b.length(who);
                    if (t > s.first + e && (g.collar >= 0 ? (b.ringed(who) || t < s.second - e) && p.z < b.collarZ(g, p) - 0.010 * u : t < s.second - e)) return true;
                }
            }
            if (g.skirt) {
                const double z = b.F.hipZ - p.z;
                if (z > std::max(g.skirtFrom, 0.0) && z < g.skirtTo - 0.03 * u && std::fabs(p.x) < b.F.hipX + b.F.thighR * 1.5 + z * 0.2) return true;
            }
            return false;
        }
    };
    struct GarmentView {
        const Builder& b; const Garment& g; const Field& covered;
        struct Near { std::vector<uint32_t> a, b; };
        double at(const Vec3& p) const { return b.wearAt(g, covered, nullptr, nullptr, p); }
        double at(const Vec3& p, const Near& n) const { return b.wearAt(g, covered, &n.a, &n.b, p); }
        void nearby(const Vec3& c, double r, Near& n) const { covered.nearby(c, r, n.a); g.own.nearby(c, r, n.b); }
    };
};
}  // namespace

double Skin::collarZ(double height, const Vec3& p) const {
    const double tilt = 0.020 * tall * std::clamp(1 - 1.1 * height, 0.35, 1.0), y = std::clamp((p.y - 0.004 * tall) / (neckR * 1.3), -2.0, 1.3);
    return neckZ + height * neckLong * 0.9 + tilt * (y < 0 ? 1.05 : 0.6) * y + 0.32 * p.x * p.x / neckR;
}
std::shared_ptr<const Skin> bodySkin(const Body& b, int coarse) {
    // La clave son solo los datos que cambian la geometría.
    std::string key;
    for (const auto& [k, v] : b.params) if (k != "encorvado" && k != "barba" && k != "pecas" && k != "cejas" && k != "ojo_izq" && k != "ojo_der" && k != "ojos_forma" && k != "parpado" && k != "pestanas" && k != "cejas_forma" && k != "arrugas" && k != "ojeras") key += k + "=" + Json(v).dump() + ";";
    for (const std::string& m : b.missing) key += m + ",";
    for (const Json& w : b.wear) {
        if (w.boolean("off", false)) { key += "-"; continue; }
        Json g = Json::object();
        for (const char* k : {"cover", "add", "cut", "over", "parts", "skirt", "thick", "fold", "foldSize", "area", "detail", "covers"}) if (!w[k].isNull()) g.set(k, w[k]);
        key += g.dump();
    }
    static std::mutex lock;
    static std::deque<std::pair<std::string, std::shared_ptr<const Skin>>> memory;
    {
        const std::lock_guard<std::mutex> hold(lock);
        if (coarse <= 1) for (const auto& m : memory) if (m.first == key) return m.second;
        if (coarse == 0) coarse = 2;
        if (coarse > 1) { key = "x" + std::to_string(coarse) + ";" + key; for (const auto& m : memory) if (m.first == key) return m.second; }
    }
    Builder x(b);
    x.rough = coarse;
    x.run(b);
    auto made = std::make_shared<const Skin>(std::move(x.skin));
    const std::lock_guard<std::mutex> hold(lock);
    memory.push_back({key, made});
    if (memory.size() > 48) memory.pop_front();
    return made;
}
std::vector<Node> bodySkeleton(const Body& b) { return Frame(b).nodes; }
void spreadArms(Scene& s, Id root, double from, double to) {
    if (from == to) return;
    for (const char* n : {"brazo_izq", "brazo_der"})
        if (Node* a = s.find(s.findPart(n, root))) a->local.rot = openArm(a->local.rot, n[6] == 'i' ? to - from : from - to);
}
double armSpread(const Body& b) { return Frame(b).spread; }

void setBody(Scene& s, Id root, const Body& b) {
    Node* r = s.find(root);
    if (!r) return;
    const std::shared_ptr<const Body> before = r->body;
    r->body = std::make_shared<const Body>(b);
    std::map<Id, Id> ids{{0, root}};
    const std::vector<Node> made = bodySkeleton(b);
    for (size_t i = 0; i < made.size(); ++i) {
        const Id parent = ids.at(made[i].parent);
        Id have = s.findPart(made[i].name, root);
        if (!have) {
            Node n = made[i];
            n.id = 0;
            n.parent = parent;
            have = s.add(std::move(n));
        } else if (i == 0) {
            // La cadera conserva su altura relativa: agachado sigue agachado.
            Vec3& p = s.find(have)->local.pos;
            p = before ? p * (made[0].local.pos.z / Frame(*before).hipZ) : made[0].local.pos;
        } else s.find(have)->local.pos = made[i].local.pos;
        ids[Id(i + 1)] = have;
    }
    if (before) spreadArms(s, root, armSpread(*before), armSpread(b));
}

PosedSkin poseSkin(const Scene& s, size_t rootIndex, const std::vector<Mat4>& world, int coarse) {
    const Node& root = s.nodes()[rootIndex];
    PosedSkin out;
    // Un animal puede tener otro tamaño: su piel se guarda sin aumento.
    const double grow = root.creature ? root.size : 1;
    out.skin = root.creature ? creatureSkin(*root.creature, coarse) : bodySkin(*root.body, coarse);
    const Skin& k = *out.skin;
    // Cada hueso: giro y traslación desde la postura neutra (cuaternión dual).
    struct Dual { Quat r, d; };
    std::vector<Dual> dq(k.bones.size());
    out.nodeOf.assign(k.bones.size(), uint32_t(rootIndex));
    std::map<std::string, uint32_t> names;
    {   // las piezas del propio personaje; el padre siempre va antes que el hijo
        const Node* first = s.nodes().data();
        std::vector<char> mine(s.nodes().size(), 0);
        mine[rootIndex] = 1;
        names.emplace(root.name, uint32_t(rootIndex));
        for (size_t i = rootIndex + 1; i < mine.size(); ++i) {
            const Node& n = first[i];
            if (!n.parent || n.unit || n.skinned() || n.jointed || !n.rig.empty()) continue;
            const size_t up = size_t(s.find(n.parent) - first);
            if (mine[up]) { mine[i] = 1; names.emplace(n.name, uint32_t(i)); }
        }
    }
    const auto dual = [](const Mat4& m) {
        const Quat r = Quat::fromMatrix(m).normalized();
        const Vec3 t = m.translation() * 0.5;
        return Dual{r, Quat{0, t.x, t.y, t.z} * r};
    };
    Mat4 headWorld;
    for (size_t b = 0; b < k.bones.size(); ++b) {
        const auto it = names.find(k.bones[b].name);
        Mat4 m = world[rootIndex];
        if (it != names.end()) { out.nodeOf[b] = it->second; Mat4 back = k.bones[b].inverse; for (auto& line : back.m) line[3] *= grow; m = world[it->second] * back; }
        if (k.bones[b].name == "cabeza") headWorld = m;
        dq[b] = dual(m);
    }
    const double open = root.face ? root.face->mouthOpen : 0;
    Mat4 jaw;
    const bool moves = open > 0;
    if (moves) {
        const Quat q = Quat::axisAngle({1, 0, 0}, rad(15) * open);
        jaw = headWorld * Pose{q, k.jawAxis - q.rotate(k.jawAxis)}.matrix();
    }
    out.pos.resize(k.pos.size());
    out.nrm.resize(k.pos.size());
    static const Body plain;
    const Stoop bent(root.creature ? plain : *root.body, k.hipZ, k.neckZ);
    std::vector<char> spine(k.bones.size(), 0);
    if (bent.size > 0) for (size_t b = 0; b < k.bones.size(); ++b) spine[b] = k.bones[b].name == "torso" || k.bones[b].name == "cadera";
    for (size_t v = 0; v < k.pos.size(); ++v) {
        Quat r{0, 0, 0, 0}, d{0, 0, 0, 0};
        const Quat& first = dq[k.bone[v][0]].r;
        for (size_t i = 0; i < 4; ++i) {
            double w = double(k.weight[v][i]);
            if (w <= 0) continue;
            const Dual& q = dq[k.bone[v][i]];
            if (q.r.w * first.w + q.r.x * first.x + q.r.y * first.y + q.r.z * first.z < 0) w = -w;  // camino corto
            r = {r.w + q.r.w * w, r.x + q.r.x * w, r.y + q.r.y * w, r.z + q.r.z * w};
            d = {d.w + q.d.w * w, d.x + q.d.x * w, d.y + q.d.y * w, d.z + q.d.z * w};
        }
        const double n = 1 / std::sqrt(r.norm2());
        r = {r.w * n, r.x * n, r.y * n, r.z * n};
        d = {d.w * n, d.x * n, d.y * n, d.z * n};
        const Quat t = d * r.conj();
        Vec3 p = k.pos[v] * grow, m = k.nrm[v];
        if (bent.size > 0) {
            double w = 0;
            for (size_t i = 0; i < 4; ++i) if (spine[k.bone[v][i]]) w += double(k.weight[v][i]);
            if (w > 0) { p = p + bent.shift(p.z) * w; m = normalized(Vec3{m.x, m.y, m.z - w * bent.slope(k.pos[v].z) * m.y}); }
        }
        out.pos[v] = r.rotate(p) + Vec3{t.x, t.y, t.z} * 2;
        out.nrm[v] = r.rotate(m);
        if (moves && k.jaw[v] > 0) {
            const double j = double(k.jaw[v]);
            out.pos[v] = out.pos[v] * (1 - j) + jaw.point(k.pos[v]) * j;
            out.nrm[v] = normalized(out.nrm[v] * (1 - j) + jaw.rotate(k.nrm[v]) * j);
        }
    }
    return out;
}
}  // namespace art
