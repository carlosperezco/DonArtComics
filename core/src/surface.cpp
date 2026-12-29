#include "artcore/i18n.hpp"
#include "surface.hpp"
#include <algorithm>
#include "artcore/project.hpp"
#include "artcore/render.hpp"
#include "field.hpp"
namespace art {
namespace {
double sat(double v) { return std::clamp(v, 0.0, 1.0); }
double ramp(double a, double b, double x) { const double t = sat((x - a) / (b - a)); return t * t * (3 - 2 * t); }
Color scale(Color c, double k) {
    const auto f = [&](uint8_t v) { return uint8_t(std::clamp(v * k, 0.0, 255.0)); };
    return {f(c.r), f(c.g), f(c.b)};
}
Color blend(Color a, Color b, double t) {
    t = sat(t);
    const auto f = [&](uint8_t x, uint8_t y) { return uint8_t(x + (y - x) * t + 0.5); };
    return {f(a.r, b.r), f(a.g, b.g), f(a.b, b.b)};
}
double cell(double x, double y) {  // valor fijo de cada casilla, 0..1
    uint32_t h = uint32_t(int(std::floor(x))) * 374761393u + uint32_t(int(std::floor(y))) * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return (h ^ (h >> 16)) / 4294967295.0;
}
double frac(double x) { return x - std::floor(x); }
double fbm(Vec3 p, int n) {
    double s = 0, a = 0.5;
    for (int i = 0; i < n; ++i) { s += a * noise3(p); p = p * 2.03 + Vec3{3.1, 1.7, 5.3}; a *= 0.5; }
    return s;
}
// Distancia al borde de la piedra más cercana (Worley), 0 en la junta.
double stones(double x, double y, double* id) {
    double d1 = 9, d2 = 9;
    for (int j = -1; j <= 1; ++j)
        for (int i = -1; i <= 1; ++i) {
            const double cx = std::floor(x) + i, cy = std::floor(y) + j;
            const double px = cx + 0.15 + 0.7 * cell(cx, cy), py = cy + 0.15 + 0.7 * cell(cx + 57, cy + 13);
            const double d = std::sqrt((px - x) * (px - x) + (py - y) * (py - y));
            if (d < d1) { d2 = d1; d1 = d; *id = cell(cx + 9, cy + 31); } else d2 = std::min(d2, d);
        }
    return d2 - d1;
}
}  // namespace
const std::vector<std::pair<const char*, const char*>>& patternNames() {
    static const std::vector<std::pair<const char*, const char*>> n = {
        {"", "Liso"}, {"ladrillo", "Ladrillo"}, {"piedra", "Piedra"}, {"teja", "Tejas"}, {"madera", "Madera"}, {"adoquin", "Adoquín"}, {"arena", "Arena"}, {"agua", "Agua"},
        {"yeso", "Yeso"}, {"tela", "Tela"}, {"punto", "Tejido de punto"}, {"rayas", "Rayas"}, {"voleibol", "Balón de voleibol"}, {"pelo", "Pelo"}, {"hierba", "Hierba"},
        {"malla", "Cota de malla"}, {"flores", "Flores"}, {"cuero", "Cuero"}, {"hojas", "Hojas"}, {"luz", "Luz propia (sin sombra)"}, {"paja", "Paja"}, {"chapa", "Chapa ondulada"}, {"rizo", "Rizos"},
        {"corteza", "Corteza"}, {"monte", "Ladera de montaña"}, {"roca", "Roca"}, {"flor", "Hojas con flores"}, {"fruto", "Hojas con frutos"}, {"asfalto", "Asfalto"}, {"vidrio", "Cristal (se enciende de noche)"}, {"plumas", "Plumas"},
        {"baldosa", "Baldosas"}, {"damero", "Baldosas de dos colores"}, {"azulejo", "Azulejos"}, {"parquet", "Tarima"}, {"papel", "Papel a rayas"}, {"lunares", "Lunares"}, {"cuadros", "Cuadros de mantel"}};
    return n;
}
Pattern patternByName(const std::string& name) {
    const auto& n = patternNames();
    for (size_t i = 0; i < n.size(); ++i) if (name == n[i].first) return Pattern(i);
    return Pattern::None;
}
Look wearLook(const Body& b, const Json& whole, int part) {
    Look k;
    Json w = whole;
    if (part >= 0)  // la pieza cambia lo que indique sobre la prenda
        for (const auto& [name, v] : whole["parts"].items()[size_t(part)].members())
            if (name == "color" || name == "color2" || name == "pattern" || name == "patternSize" || name == "shine") w.replace(name, v);
    const Json& c = w["color"];
    k.color = c.isNull() || c.string() == "pelo" ? b.color("pelo") : c.string() == "piel" ? b.color("piel") : colorFromJson(c, {});
    k.second = colorFromJson(w["color2"], {250, 248, 242});
    k.pattern = patternByName(w.string("pattern", ""));
    k.size = std::clamp(w.number("patternSize", 1), 0.01, 100.0);
    k.shine = sat(w.number("shine", 0));
    return k;
}
std::shared_ptr<const std::vector<Trim>> compileTrims(const Json& wear, const Skin& s) {
    const Json& list = wear["paint"];
    if (list.isNull()) return {};
    auto out = std::make_shared<std::vector<Trim>>();
    const auto vec = [](const Json& j, const Vec3& def) { return j.isNull() ? def : Vec3{j.items().at(0).number(), j.items().at(1).number(), j.items().at(2).number()}; };
    for (const Json& p : list.items()) {
        const std::string bone = p.string("bone", "torso"), side = p.string("side", ""), shape = p.string("shape", "box");
        bool any = false;
        for (const char* e : {"", "_izq", "_der"}) {
            const auto it = std::find_if(s.bones.begin(), s.bones.end(), [&](const Skin::Bone& q) { return q.name == bone + e; });
            if (it == s.bones.end()) continue;
            any = true;
            const bool right = e[0] && e[1] == 'd';
            if (!side.empty() && e[0] && (side == "der") != right) continue;
            for (int k = 0; k < (!e[0] && p.boolean("both", false) ? 2 : 1); ++k) {
                const double sx = right || k ? -1 : 1, unit = bone == "cabeza" ? s.face.unit : s.unit;
                Trim t;
                t.color = colorFromJson(p["color"], {250, 248, 242});
                t.shade = std::clamp(p.number("shade", 0), 0.0, 4.0);
                t.fill = !p.boolean("line", false);
                t.edge = p.boolean("edge", true);
                t.width = std::clamp(p.number("width", 0.003), 0.0005, 0.05) * s.unit;
                if (!p["collar"].isNull()) {        // ribete del escote, de este ancho
                    double height = -1;
                    for (const Json& c : wear["cover"].isNull() ? std::vector<Json>{} : wear["cover"].items()) if (c.items().at(0).string() == "cuello") height = c.items().at(2).number();
                    if (height < 0) throw std::runtime_error(tr("un ribete de cuello necesita una prenda que llegue al cuello"));
                    Skin only;
                    only.neckZ = s.neckZ; only.neckR = s.neckR; only.neckLong = s.neckLong; only.tall = s.tall;
                    t.kind = Trim::Ring;
                    t.half = {std::clamp(p["collar"].number(), 0.002, 0.1) * s.unit, 0, 0};
                    t.under = std::make_shared<const std::function<double(const Vec3&)>>([only, height](const Vec3& q) { return only.collarZ(height, q) - q.z; });
                } else if (!p["from"].isNull()) {
                    t.kind = Trim::Band;
                    t.bone = int(it - s.bones.begin());
                    const bool trunk = bone == "torso" || bone == "cadera";      // 0 en la cadera, 1 en el cuello
                    t.inverse = trunk ? Pose{{}, {0, 0, s.hipZ}}.matrix().rigidInverse() : it->inverse;
                    t.half = {p["from"].number(), p.number("to", 1), trunk ? s.neckZ - s.hipZ : it->length};
                    if (trunk) t.bone = -1;
                } else {
                    Vec3 c = vec(p["pos"], {}) * unit, a = vec(p["euler"], {});
                    c.x *= sx;
                    const Mat4 at = bone == "cabeza" ? Pose{{}, s.face.center}.matrix() : it->bind;
                    t.inverse = (at * Pose{Quat::euler(rad(a.x), rad(a.y) * sx, rad(a.z) * sx), c}.matrix()).rigidInverse();
                    t.half = vec(p["dims"], {0.02, 0.05, 0.02}) * unit;
                    t.kind = shape == "ellipsoid" ? Trim::Oval : Trim::Box;
                    if (!p["path"].isNull()) {
                        const auto& v = p["path"].items();
                        if (v.size() < 6 || v.size() % 2 || v.size() > 400) throw std::runtime_error(tr("prenda: contorno no válido"));
                        t.kind = Trim::Path;
                        t.half = {0, t.half.y, 0};
                        for (size_t i = 0; i < v.size(); i += 2) {
                            t.path.push_back({v[i].number() * unit * sx, v[i + 1].number() * unit});
                            t.half.x = std::max(t.half.x, std::fabs(t.path.back().x)); t.half.z = std::max(t.half.z, std::fabs(t.path.back().y));
                        }
                    }
                }
                out->push_back(std::move(t));
            }
            if (!e[0]) break;
        }
        if (!any) throw std::runtime_error(tr("la prenda usa un hueso desconocido: ") + bone);
    }
    if (out->empty()) return {};
    return out;
}
// Distancia con signo al contorno: negativa dentro.
static double pathDistance(const std::vector<Point>& p, double x, double y) {
    double best = 1e18;
    bool in = false;
    for (size_t i = 0, j = p.size() - 1; i < p.size(); j = i++) {
        const double ex = p[j].x - p[i].x, ey = p[j].y - p[i].y, wx = x - p[i].x, wy = y - p[i].y;
        const double h = std::clamp((wx * ex + wy * ey) / std::max(ex * ex + ey * ey, 1e-18), 0.0, 1.0), dx = wx - ex * h, dy = wy - ey * h;
        best = std::min(best, dx * dx + dy * dy);
        if ((p[i].y > y) != (p[j].y > y) && x < ex * (y - p[i].y) / ey + p[i].x) in = !in;
    }
    return in ? -std::sqrt(best) : std::sqrt(best);
}
void paintTrims(const Look& k, const Vec3& rest, double pixel, bool fine, Surface& m) {
    // El sombreado del tejido se conserva bajo el color cosido.
    const auto lum = [](Color c) { return 0.3 * c.r + 0.59 * c.g + 0.11 * c.b; };
    const double weave = fine ? std::clamp(lum(m.color) / std::max(lum(k.color), 1.0), 0.6, 1.3) : 1;
    for (const Trim& t : *k.trims) {
        if (t.bone >= 0 && t.bone != k.bone) continue;
        const Vec3 q = t.inverse.point(rest);
        double d;
        if (t.kind == Trim::Ring) d = (*t.under)(rest) - t.half.x;
        else if (t.kind == Trim::Band) {
            const double z = q.z / t.half.z;
            d = std::max(t.half.x - z, z - t.half.y) * t.half.z;
        } else {
            const double x = std::fabs(q.x), z = std::fabs(q.z), w = 2 * t.width + pixel;
            if (std::fabs(q.y) > t.half.y || x > t.half.x + w || z > t.half.z + w) continue;
            if (t.kind == Trim::Box) d = std::max(x - t.half.x, z - t.half.z);
            else if (t.kind == Trim::Oval) d = (std::sqrt(x * x / (t.half.x * t.half.x) + z * z / (t.half.z * t.half.z)) - 1) * std::min(t.half.x, t.half.z);
            else d = pathDistance(t.path, q.x, q.z);
        }
        const double line = std::max(t.width, pixel * 0.55);
        const Color own = t.shade > 0 ? scale(k.color, t.shade) : t.color;
        if (t.fill && d < 0) m.color = scale(own, weave);
        if (t.edge && std::fabs(d) < line * 0.5) m.color = scale(t.fill ? own : m.color, fine ? 0.62 : 0.42);
    }
}
std::vector<Ink> compileMarks(const Body& b, const Skin& s) {
    std::vector<Ink> out;
    for (const Json& m : b.marks) {
        Ink k;
        const std::string bone = m.string("bone", "torso");
        const auto it = std::find_if(s.bones.begin(), s.bones.end(), [&](const Skin::Bone& q) { return q.name == bone; });
        if (it == s.bones.end()) continue;
        k.bone = int(it - s.bones.begin());
        const double t = std::clamp(m.number("along", 0.5), -0.2, 1.2), side = bone.size() > 4 && !bone.compare(bone.size() - 4, 4, "_der") ? -1 : 1;
        k.size = std::clamp(m.number("size", 8), 0.3, 120.0) / 100;
        k.around = rad(m.number("around", 0));
        k.repeat = m.boolean("wrap", false);
        k.opacity = sat(m.number("opacity", 0.85));
        k.flip = m.boolean("flip", false) ? -1 : 1;
        k.raised = m.string("kind", "") == "cicatriz";
        k.color = colorFromJson(m["color"], {32, 40, 58});
        const auto [sn, cs] = det::sincos(rad(m.number("turn", 0)));
        k.sinTurn = sn; k.cosTurn = cs;
        // Un marco común: Z a lo largo hacia arriba, +Y al frente, +X hacia fuera.
        Mat4 frame;
        if (bone == "torso" || bone == "cabeza" || bone == "cuello") {
            const Mat4 turn = Pose{Quat::axisAngle({0, 0, 1}, kPi), {}}.matrix();   // frente del personaje: -Y
            Vec3 c = bone == "cabeza" ? s.face.center : it->bind.translation();
            if (bone == "cabeza") { k.z = (t - 0.5) * s.face.unit; k.round = false; k.most = s.face.unit; }
            else if (bone == "torso") { c.z = s.hipZ; k.z = t * (s.neckZ - s.hipZ); k.round = false; k.most = 0.6 * s.unit; }
            else { k.z = t * 0.09 * s.unit; k.most = 0.14 * s.unit; }
            frame = Pose{{}, c}.matrix() * turn;
        } else {
            frame = it->bind * Pose{Quat::axisAngle({0, 1, 0}, kPi), {}}.matrix();   // Z apuntando al hombro
            k.z = -t * it->length;
            k.most = 0.20 * s.unit;
        }
        // Tras los giros, +X local queda a un lado u otro: se fija hacia fuera del cuerpo.
        const bool centered = bone == "torso" || bone == "cabeza" || bone == "cuello";
        k.around *= centered ? -1 : -side;
        if (k.repeat && bone == "torso") { k.round = k.belt = true; }
        k.inverse = frame.rigidInverse();
        // Radio medio de la piel a esa altura.
        double sum = 0;
        int n = 0;
        const Skin::Layer& skin = s.layers.front();
        for (size_t i = skin.firstTri * 3; i < (skin.firstTri + skin.tris) * 3; i += 3) {
            const Vec3 q = k.inverse.point(s.pos[s.idx[i]]);
            const double r = std::sqrt(q.x * q.x + q.y * q.y);
            if (std::fabs(q.z - k.z) < 0.015 * s.unit && r < k.most && s.owner[i / 3] == k.bone) { sum += r; ++n; }
        }
        k.radius = n ? sum / n : 0.05 * s.unit;
        k.most = std::max(k.radius * 1.9, 0.03 * s.unit) + (k.round ? 0 : 1);
        if (k.repeat) k.size = 2 * kPi * k.radius / std::max(1.0, std::floor(2 * kPi * k.radius / k.size + 0.5));
        if (const std::string name = m.string("image", ""); !name.empty()) {
            const auto a = b.images.find(name);
            if (a == b.images.end()) continue;
            const Bitmap& im = a->second->image;
            k.aspect = double(im.height) / im.width;
            Ink::Level l{im.width, im.height, im.rgba};
            for (size_t i = 0; i + 3 < l.rgba.size(); i += 4) for (size_t c = 0; c < 3; ++c) l.rgba[i + c] = uint8_t(l.rgba[i + c] * l.rgba[i + 3] / 255);
            k.image.push_back(std::move(l));
            while (k.image.back().w > 1 && k.image.back().h > 1) {  // mitades sucesivas, para verlo de lejos sin ruido
                const Ink::Level& u = k.image.back();
                Ink::Level d;
                d.w = u.w / 2; d.h = u.h / 2;
                d.rgba.resize(size_t(d.w) * size_t(d.h) * 4);
                for (int y = 0; y < d.h; ++y) for (int x = 0; x < d.w; ++x) for (int c = 0; c < 4; ++c) {
                    const auto at = [&](int dx, int dy) { return int(u.rgba[(size_t(y * 2 + dy) * size_t(u.w) + size_t(x * 2 + dx)) * 4 + size_t(c)]); };
                    d.rgba[(size_t(y) * size_t(d.w) + size_t(x)) * 4 + size_t(c)] = uint8_t((at(0, 0) + at(1, 0) + at(0, 1) + at(1, 1) + 2) / 4);
                }
                k.image.push_back(std::move(d));
            }
        } else {
            if (m["paths"].isNull()) continue;
            for (const Json& p : m["paths"].items()) {
                const auto& v = p.items();
                if (v.size() < 6 || v.size() % 2 || v.size() > 4000) throw std::runtime_error(tr("marca: contorno no válido"));
                std::vector<Point> line;
                for (size_t i = 0; i < v.size(); i += 2) line.push_back({v[i].number(), v[i + 1].number()});
                k.paths.push_back(std::move(line));
            }
        }
        out.push_back(std::move(k));
    }
    return out;
}
// Mezcla la marca con el color de la piel en ese punto.
static void applyInk(const Ink& k, const Vec3& rest, double pixel, bool fine, Surface& m) {
    const Vec3 q = k.inverse.point(rest);
    const double up = (q.z - k.z) / k.size;
    if (std::fabs(up) > 1.5) return;
    double across;
    if (k.round) {
        if (q.x * q.x + q.y * q.y > k.most * k.most) return;
        double a = det::atan2(q.x, q.y) - k.around;
        a -= 2 * kPi * std::floor(a / (2 * kPi) + 0.5);
        across = a * k.radius / k.size;
    } else {
        const auto [s, c] = det::sincos(k.around);
        if (q.x * s + q.y * c <= 0) return;        // la otra cara del cuerpo
        across = (q.x * c - q.y * s) / k.size;
    }
    if (k.repeat) across -= std::floor(across + 0.5);
    // X crece hacia la izquierda de quien mira: se invierte para no ver el dibujo en espejo.
    across *= -k.flip;
    const double x = k.repeat ? across : across * k.cosTurn + up * k.sinTurn, y = k.repeat ? up : -across * k.sinTurn + up * k.cosTurn;
    if (std::fabs(x) > 0.5 || std::fabs(y) > 0.5 * std::max(k.aspect, 1.0)) return;
    if (!k.image.empty()) {
        const double v = 0.5 - y / k.aspect;
        if (v < 0 || v >= 1) return;
        const double foot = pixel / k.size * k.image[0].w;
        size_t l = 0;
        for (double f = foot; f > 1.5 && l + 1 < k.image.size(); f /= 2) ++l;
        const Ink::Level& im = k.image[l];
        const double px = (x + 0.5) * im.w - 0.5, py = v * im.h - 0.5;
        const int ix = int(std::floor(px)), iy = int(std::floor(py));
        double c[4] = {0, 0, 0, 0};
        for (int j = 0; j < 2; ++j) for (int i = 0; i < 2; ++i) {
            const double w = (i ? px - ix : 1 - px + ix) * (j ? py - iy : 1 - py + iy);
            const uint8_t* t = &im.rgba[(size_t(std::clamp(iy + j, 0, im.h - 1)) * size_t(im.w) + size_t(std::clamp(ix + i, 0, im.w - 1))) * 4];
            for (int n = 0; n < 4; ++n) c[n] += w * t[n];
        }
        const double a = c[3] / 255;
        const auto over = [&](uint8_t under, double top) { return uint8_t(std::clamp(under + (top + under * (1 - a) - under) * k.opacity + 0.5, 0.0, 255.0)); };
        m.color = {over(m.color.r, c[0]), over(m.color.g, c[1]), over(m.color.b, c[2])};
        return;
    }
    bool in = false;
    for (const auto& p : k.paths)
        for (size_t i = 0, j = p.size() - 1; i < p.size(); j = i++)
            if ((p[i].y > y) != (p[j].y > y) && x < (p[j].x - p[i].x) * (y - p[i].y) / (p[j].y - p[i].y) + p[i].x) in = !in;
    if (!in) return;
    m.color = blend(m.color, k.color, k.opacity);
    if (k.raised && fine) m.shine = 0.45;
}
// Montaña: hierba abajo, roca en lo empinado y nieve arriba (size es la cota de nieve).
static void paintMount(const Look& k, const Vec3& p, const Vec3& n, double pixel, bool fine, Surface& m, Vec3& bent) {
    const double w = fbm(p * 0.05, 4), q = fbm(p * 0.3, 3) * sat(2 - pixel / 1.5), strata = noise3({p.x * 0.01, p.y * 0.01, p.z * 0.35 + w * 3});
    const auto step = [&](double lo, double hi, double v) { const double t = ramp(lo, hi, v); return fine ? t : t > 0.5 ? 1.0 : 0.0; };
    const double green = step(0.60, 0.80, n.z + 0.25 * w + 0.15 * q) * (1 - step(0.45, 0.8, p.z / k.size + 0.3 * w));
    const double snow = step(-0.06, 0.06, p.z / k.size - 1 + 0.22 * w + 0.06 * q) * step(0.30, 0.52, n.z + 0.22 * q);
    Color c = fine ? scale(k.color, 1 + 0.16 * strata + 0.35 * q + 0.15 * w) : scale(k.color, strata > 0.25 ? 0.88 : 1);
    c = blend(c, fine ? scale(k.second, 1 + 0.3 * q + 0.2 * w) : k.second, green);
    m.color = blend(c, {244, 247, 252}, snow);
    if (fine) bent = normalized(n + Vec3{noise3(p * 0.35), noise3(p * 0.35 + Vec3{5, 0, 0}), 0} * (0.45 * (1 - 0.7 * snow) * sat(2 - pixel / 1.2)));
}
double cloud(double x, double y) {
    const double v = fbm({x * 0.55 + 4, y * 0.55, 0.5}, 5) + 0.5;
    return ramp(0.52, 0.82, v) * 0.95;
}

void paintPattern(const Look& k, const Vec3& p, const Vec3& n, double pixel, bool fine, Surface& m, Vec3& bent) {
    if (k.pattern == Pattern::Glass) {
        if (k.lit > 0) { m.color = blend(k.color, {255, 214, 138}, k.lit); m.glow = 0.9 * k.lit; }
        return;
    }
    if (k.pattern == Pattern::Mount) return paintMount(k, p, n, pixel, fine, m, bent);
    // Coordenadas sobre la cara: a horizontal, b hacia arriba.
    Vec3 ta{1, 0, 0}, tb;
    if (std::fabs(n.x) > 0.8) { ta = {0, 1, 0}; tb = normalized(cross(n, ta)); if (tb.z < 0) tb = -tb; }
    else tb = normalized(cross(n, ta));
    const double s = k.size;
    double a = dot(p, ta) / s, b = dot(p, tb) / s;
    // shade: tono 0..2; period: tamaño del detalle en metros.
    double period = 0.1, shade = 1;
    Color base = k.color;
    const auto relief = [&](auto f, double da, double strength) {
        if (!fine) return;
        const double fade = sat(1.6 - pixel / (period * s * 0.35));
        if (fade <= 0) return;
        const double ga = (f(a + da, b) - f(a - da, b)) / (2 * da), gb = (f(a, b + da) - f(a, b - da)) / (2 * da);
        bent = n - (ta * ga + tb * gb) * (strength * fade);
    };
    switch (k.pattern) {
        case Pattern::Brick: {
            const double w = 0.25, t = 0.075;
            period = t;
            const double row = std::floor(b / t), x = a / w + 0.5 * (row - 2 * std::floor(row / 2));
            const double ex = std::min(frac(x), 1 - frac(x)) * w, ey = std::min(frac(b / t), 1 - frac(b / t)) * t;
            const double joint = std::min(ex, ey) < 0.006 ? 1 : 0;
            shade = 0.86 + 0.28 * cell(x, row + 300);
            if (joint > 0) { base = blend(k.color, {205, 198, 186}, 0.6); shade = 0.95; }
            break;
        }
        case Pattern::Stone: {
            const double t = 0.42;
            period = t * 0.5;
            const double row = std::floor(b / t), w = 0.55 + 0.35 * cell(row, 77), x = a / w + 0.37 * row;
            const double ex = std::min(frac(x), 1 - frac(x)) * w, ey = std::min(frac(b / t), 1 - frac(b / t)) * t, e = std::min(ex, ey);
            shade = (e < 0.012 ? 0.62 : 0.88 + 0.2 * cell(x, row + 90)) * (fine ? 1 + 0.16 * fbm(p * (6 / s), 3) : 1);
            relief([&](double u, double v) {
                const double r2 = std::floor(v / t), w2 = 0.55 + 0.35 * cell(r2, 77), x2 = u / w2 + 0.37 * r2;
                return ramp(0.0, 0.05, std::min(std::min(frac(x2), 1 - frac(x2)) * w2, std::min(frac(v / t), 1 - frac(v / t)) * t)) * 0.03 + 0.012 * noise3({u * 9, v * 9, 3});
            }, 0.008, 1.0);
            break;
        }
        case Pattern::Tile: {
            const double w = 0.22, t = 0.34;
            period = w;
            const double row = std::floor(b / t), x = a / w + 0.5 * (row - 2 * std::floor(row / 2));
            const double u = frac(x) - 0.5, v = frac(b / t);
            shade = 0.80 + 0.32 * cell(x, row + 40);
            if (v < 0.10 + 0.30 * u * u) shade *= 0.55;               // borde de la teja de encima
            else if (std::fabs(u) > 0.46) shade *= 0.72;
            relief([&](double q, double v2) { const double r2 = std::floor(v2 / t), z = frac(q / w + 0.5 * (r2 - 2 * std::floor(r2 / 2))) - 0.5; return 0.05 * (1 - 4 * z * z) - 0.04 * frac(v2 / t); }, 0.006, 1.0);
            break;
        }
        case Pattern::Wood: {
            const double t = 0.16;
            period = t;
            const double row = std::floor(b / t), e = std::min(frac(b / t), 1 - frac(b / t)) * t;
            shade = e < 0.006 ? 0.55 : 0.88 + 0.2 * cell(row, 5);
            if (fine && e >= 0.006) shade *= 1 + 0.22 * noise3({a * 2.2 + 13 * row, b * 38, row}) + 0.10 * noise3({a * 6, b * 110, row});
            break;
        }
        case Pattern::Cobble: {
            period = 0.16;
            double id = 0;
            const double e = stones(a / 0.24, b / 0.24, &id);
            shade = e < 0.10 ? 0.58 : 0.84 + 0.3 * id;
            relief([&](double u, double v) { double z = 0; return ramp(0.0, 0.45, stones(u / 0.24, v / 0.24, &z)) * 0.05; }, 0.01, 1.2);
            break;
        }
        case Pattern::Sand: {
            period = 0.10;
            if (fine) {
                shade = 1 + 0.10 * fbm(p * (1.3 / s), 4) + 0.10 * noise3(p * (160 / s)) * sat(1.5 - pixel / 0.004);
                relief([&](double u, double v) { return 0.050 * noise3({u * 2.1, v * 2.6, 0}) + 0.020 * noise3({u * 8, v * 8, 4}); }, 0.02, 1.0);
            }
            break;
        }
        case Pattern::Water: {
            period = 0.8;
            m.shine = std::max(m.shine, 0.55);
            const double w = noise3({a * 0.35, b * 1.1, 0}) + 0.5 * noise3({a * 0.9, b * 2.8, 3});
            if (fine) { shade = 1 + 0.10 * w; period = 2.4; relief([&](double u, double v) { return 0.16 * noise3({u * 0.5, v * 1.5, 0}) + 0.06 * noise3({u * 1.4, v * 4.0, 3}); }, 0.05, 1.0); }
            if (w > (fine ? 0.62 : 0.55)) base = blend(k.color, {255, 255, 255}, fine ? sat((w - 0.62) * 3) : 0.55);
            break;
        }
        case Pattern::Plaster:
            if (fine) { shade = 1 + 0.10 * fbm(p * (1.7 / s), 4); period = 0.1; relief([&](double u, double v) { return 0.0035 * noise3({u * 30, v * 30, 1}) + 0.003 * noise3({u * 9, v * 9, 6}); }, 0.008, 1.0); }
            break;
        case Pattern::Cloth:
            if (fine) shade = 1 + 0.06 * fbm(p * (9 / s), 3) + 0.05 * noise3({p.x * 400 / s, p.y * 60 / s, p.z * 60 / s}) * sat(1.5 - pixel / 0.0015);
            break;
        case Pattern::Knit: {
            const double x = frac(p.x * 120 / s) - 0.5, z = frac(p.z * 90 / s + std::fabs(x)) - 0.5;
            if (fine) shade = 1 - 0.16 * (std::fabs(z) > 0.32) * sat(1.5 - pixel / 0.003);
            break;
        }
        case Pattern::Stripes: if (frac(p.z / (0.09 * s)) < 0.5) base = k.second; break;
        case Pattern::Volley: {
            // Seis caras de tres gajos, como un balón real. Dos colores alternos.
            const Vec3 q = normalized(p - Vec3{0, 0, s});
            const double x = std::fabs(q.x), y = std::fabs(q.y), z = std::fabs(q.z);
            double u, v; int face;
            if (x >= y && x >= z) { u = q.y / x; v = q.z / x; face = 0; } else if (y >= z) { u = q.z / y; v = q.x / y; face = 1; } else { u = q.x / z; v = q.y / z; face = 2; }
            const double line = std::min(std::fabs(std::fabs(v) - 0.34), 1 - std::max(std::fabs(u), std::fabs(v)));
            base = std::fabs(v) < 0.34 ? k.color : face == 0 ? k.second : Color{250, 250, 246};
            if (line < 0.035) shade = 0.45;
            break;
        }
        case Pattern::Hair: {
            // Mechones: ruido muy estirado a lo largo de la caída.
            const double ang = det::atan2(p.y + 0.02, p.x);
            const double strand = noise3({ang * 9, p.z * 5, 1}) * 0.6 + noise3({ang * 26, p.z * 9, 7}) * 0.4;
            if (fine) { shade = 1 + 0.45 * strand + 0.18 * noise3({ang * 70, p.z * 12, 2}) * sat(1.5 - pixel / 0.002); m.shine = std::max(m.shine, 0.16 + 0.16 * strand); }
            else if (strand > 0.42) shade = 1.35;
            break;
        }
        case Pattern::Grass:
            if (fine) { period = 0.1; shade = 1 + 0.35 * fbm(p * (0.8 / s), 4) + 0.22 * noise3({a * 45, b * 14, 2}) * sat(1.6 - pixel / 0.02); }
            break;
        case Pattern::Leaves:
            if (fine) { period = 0.2; const double w = noise3(p * (7 / s)); shade = 1 + 0.45 * w + 0.2 * noise3(p * (19 / s)); bent = normalized(n + Vec3{noise3(p * (9 / s)), noise3(p * (9 / s) + Vec3{5, 0, 0}), noise3(p * (9 / s) + Vec3{0, 9, 0})} * 0.7); }
            break;
        case Pattern::Mail: {
            const double q = 0.013 * s, row = std::floor(p.z / q), ang = det::atan2(p.y, p.x) * 0.16 / q + 0.5 * (row - 2 * std::floor(row / 2));
            const double x = frac(ang) - 0.5, z = frac(p.z / q) - 0.5, r = std::sqrt(x * x + z * z), fade = sat(1.6 - pixel / (q * 0.6));
            shade = fine ? 1 + (std::fabs(r - 0.36) < 0.13 ? 0.25 : -0.55) * fade - 0.12 * (1 - fade) : 0.85;
            break;
        }
        case Pattern::Flowers: {
            const double q = 0.075 * s, ang = det::atan2(p.y, p.x) * 0.16 / q, z = p.z / q;
            const double cx = std::floor(ang), cz = std::floor(z), dx = ang - cx - 0.5 + 0.3 * (cell(cx, cz) - 0.5), dz = z - cz - 0.5 + 0.3 * (cell(cz, cx) - 0.5);
            const double r = std::sqrt(dx * dx + dz * dz), petal = 0.22 + 0.08 * det::cos(5 * det::atan2(dz, dx));
            if (r < 0.08) base = {245, 200, 70}; else if (r < petal) base = k.second;
            break;
        }
        case Pattern::Leather:
            if (fine) { shade = 1 + 0.22 * fbm(p * (14 / s), 3); m.shine = std::max(m.shine, 0.22); }
            break;
        case Pattern::Thatch: {
            const double t = 0.62;                                   // capas de paja, la de arriba sobre la de abajo
            period = 0.16;
            const double edge = 0.10 * noise3({a * 5, std::floor(b / t) * 3.7, 2}), v = frac((b + edge * 0.5) / t), row = std::floor((b + edge * 0.5) / t);
            shade = (v < 0.05 ? 0.80 : 0.92 + 0.12 * v) * (1 + 0.10 * (cell(a / 0.35, row) - 0.5));
            if (fine) shade *= 1 + 0.32 * noise3({a * 34, b * 2.2, row}) + 0.18 * noise3({a * 90, b * 4, row + 5}) * sat(1.6 - pixel / 0.006);
            relief([&](double u, double w) { return 0.05 * frac(w / t) * -1 + 0.010 * noise3({u * 30, w * 2, 1}); }, 0.008, 0.9);
            break;
        }
        case Pattern::Curls: {
            const double t = 0.030;                                  // rizos: anillos en celdas alternas
            period = t;
            const double row = std::floor(b / t), x = a / t + 0.5 * (row - 2 * std::floor(row / 2)), u = frac(x) - 0.5 + 0.35 * (cell(std::floor(x), row) - 0.5), w = frac(b / t) - 0.5, r1 = std::sqrt(u * u + w * w);
            if (fine) { shade = 1 + 0.30 * det::sin(r1 * 17) + 0.18 * noise3(p * (60 / s)); m.shine = std::max(m.shine, 0.12); }
            else if (std::fabs(r1 - 0.34) < 0.09) shade = 1.35;
            break;
        }
        case Pattern::Sheet: {
            const double t = 0.09;
            period = t;
            shade = 1 + 0.16 * det::sin(2 * kPi * a / t);
            relief([&](double u, double) { return 0.010 * det::sin(2 * kPi * u / t); }, 0.006, 1.0);
            break;
        }
        case Pattern::Bark: {
            period = 0.08;
            const double ang = det::atan2(p.y, p.x), v = fbm({ang * 5, p.z * (1.6 / s), 0.5}, 3) + 0.4 * noise3({ang * 13, p.z * (3 / s), 4});
            shade = 1 + (fine ? 0.75 * v : v < -0.22 ? -0.3 : 0);
            break;
        }
        case Pattern::Rock: {
            period = 0.25;
            const double v = fbm(p * (3 / s), 4);
            shade = 1 + (fine ? 0.5 * v + 0.15 * noise3(p * (22 / s)) : v < -0.16 ? -0.3 : 0);
            if (fine) bent = normalized(n + Vec3{noise3(p * (6 / s)), noise3(p * (6 / s) + Vec3{5, 0, 0}), noise3(p * (6 / s) + Vec3{0, 9, 0})} * (0.35 * sat(1.6 - pixel / (0.1 * s))));
            break;
        }
        case Pattern::Bloom:
        case Pattern::Fruit: {
            const bool bloom = k.pattern == Pattern::Bloom;
            period = 0.2;
            if (fine) { shade = 1 + 0.4 * noise3(p * (7 / s)); bent = normalized(n + Vec3{noise3(p * (9 / s)), noise3(p * (9 / s) + Vec3{5, 0, 0}), noise3(p * (9 / s) + Vec3{0, 9, 0})} * 0.6); }
            const Vec3 u = p + Vec3{noise3(p * 2), noise3(p * 2 + Vec3{5, 0, 0}), noise3(p * 2 + Vec3{0, 9, 0})} * (0.25 * s);
            const double g = bloom ? 0.24 : 0.42;                       // una flor o un fruto en cada cubo de una rejilla
            const Vec3 c{std::floor(u.x / (g * s)), std::floor(u.y / (g * s)), std::floor(u.z / (g * s))};
            const double id = c.x + 57 * c.z, r = bloom ? 0.20 + 0.26 * cell(id, c.y) : 0.20;
            const Vec3 o = u * (1 / (g * s)) - c - Vec3{r + (1 - 2 * r) * cell(id, c.y + 7), r + (1 - 2 * r) * cell(id, c.y + 19), r + (1 - 2 * r) * cell(id, c.y + 31)};
            if (cell(id + 3, c.y) < (bloom ? 0.95 : 0.4) && length(o - n * dot(o, n)) < r) { base = k.second; shade = fine ? 1 + 0.25 * noise3(p * (20 / s)) : 1; }
            break;
        }
        case Pattern::Asphalt: {
            period = 0.3;
            const double v = fbm(p * (0.35 / s), 3), grit = noise3(p * (45 / s)) * sat(1.6 - pixel / (0.03 * s));
            shade = fine ? 1 + 0.35 * v + 0.22 * grit : 1;
            break;
        }
        case Pattern::Feathers: {                               // un ala: hileras cortas delante y plumas largas detrás
            period = 0.05;
            const bool small_ = b < 0.10;
            const double w = small_ ? 0.055 : 0.093, row = small_ ? std::floor(b / 0.055) : 0, x = a / w + 0.5 * (row - 2 * std::floor(row / 2));
            const double u = frac(x) - 0.5, edge = small_ ? frac(b / 0.055) - 0.25 - 1.8 * u * u : 0;
            shade = small_ ? (std::fabs(edge) < 0.09 ? 0.72 : 1.04) : (std::fabs(u) > 0.455 ? 0.66 : std::fabs(u) < 0.03 ? 0.84 : 1 + 0.10 * u);
            break;
        }
        case Pattern::Tiles: case Pattern::Checker: case Pattern::Glazed: {
            const bool wall = k.pattern == Pattern::Glazed;
            const double t = wall ? 0.15 : 0.40, x = a / t, y = b / t, e = std::min(std::min(frac(x), 1 - frac(x)), std::min(frac(y), 1 - frac(y))) * t;
            period = t;
            if (k.pattern == Pattern::Checker && frac((std::floor(x) + std::floor(y)) / 2) > 0.25) base = k.second;
            shade = e < (wall ? 0.004 : 0.006) ? 0.70 : 0.97 + 0.06 * cell(x, y);
            m.shine = std::max(m.shine, wall ? 0.35 : 0.22);
            break;
        }
        case Pattern::Parquet: {
            const double t = 0.13, row = std::floor(b / t), len = 1.2, x = a / len + 0.37 * row + 0.2 * cell(row, 3), ex = std::min(frac(x), 1 - frac(x)) * len, ey = std::min(frac(b / t), 1 - frac(b / t)) * t;
            period = t;
            shade = std::min(ex, ey) < 0.004 ? 0.62 : 0.90 + 0.16 * cell(x, row + 7);
            if (fine && std::min(ex, ey) >= 0.004) shade *= 1 + 0.12 * noise3({a * 2.5 + 11 * row, b * 40, row}) + 0.06 * noise3({a * 7, b * 120, row});
            m.shine = std::max(m.shine, 0.18);
            break;
        }
        case Pattern::Paper:
            period = 0.16;
            if (frac(a / 0.16) < 0.5) base = blend(k.color, k.second, 0.35);
            break;
        case Pattern::Dots: {
            const double t = 0.22, row = std::floor(b / t), x = frac(a / t + 0.5 * (row - 2 * std::floor(row / 2))) - 0.5, y = frac(b / t) - 0.5;
            period = t;
            if (x * x + y * y < 0.022) base = k.second;
            break;
        }
        case Pattern::Gingham: {
            const double t = 0.10;
            period = t;
            base = blend(k.color, k.second, (frac(a / t) < 0.5 ? 0.5 : 0) + (frac(b / t) < 0.5 ? 0.5 : 0));
            break;
        }
        case Pattern::Mount: case Pattern::Glass:
        case Pattern::Light:
        case Pattern::None: break;
    }
    const double fade = sat(1.8 - pixel / (period * s * 0.5));
    if (!fine && shade < 0.8) shade = 0.72; else if (!fine) shade = shade > 1.2 ? 1.3 : 1;
    m.color = scale(blend(k.color, base, k.pattern == Pattern::Brick ? 0.35 + 0.65 * fade : 1), 1 + (shade - 1) * (0.25 + 0.75 * fade));
}

namespace {
// Formas de ojo, propias, en anchos de ojo: inclinación, párpados y tamaño del iris.
}  // namespace
EyeShape eyeShape(int kind) {
    static const EyeShape t[] = {{0.10, 0.62, 0.34, 0, 0.44, 1, 0},          {0.22, 0.52, 0.27, 0, 0.42, 1, 0},        {0.03, 0.80, 0.56, 0.5, 0.42, 1, 0.006},
                                 {0.27, 0.32, 0.20, 0, 0.36, 1, -0.006},     {-0.17, 0.56, 0.33, 0, 0.43, 1, 0},       {0.07, 1.10, 0.66, 0.65, 0.62, 1.45, 0.030},
                                 {0.0, 1.05, 0.95, 0.9, 0.16, 1, 0.026}};
    return t[std::clamp(kind, 0, 6)];
}
namespace {
bool heart(double x, double z) { const double a = x * x + z * z - 0.55; return a * a * a - x * x * z * z * z < 0; }
bool star(double x, double z, double size) {
    const double r = std::sqrt(x * x + z * z), a = det::atan2(x, z) / (2 * kPi) * 5, w = std::fabs(a - std::floor(a + 0.5));
    return r < size * (1 - 1.1 * w);
}
// Línea fina: distancia a una curva, en altos de cabeza.
void stroke(Surface& m, double d, double width, Color c, double strength) {
    if (d < width) m.color = blend(m.color, c, strength);
}
// Lo que se pone encima de la cara: rubor, sudor, lágrimas, enfado y edad.
void paintSigns(const Body& b, const Face& s, const Skin::FaceMap& f, const Vec3& q, double px, bool fine, Color skin, bool plain, Surface& m) {
    const double ax = std::fabs(q.x), line = std::max(0.0030, px * 0.5);
    const double age = std::max(b.get("arrugas"), ramp(48, 82, b.get("edad")));
    if (age > 0.02 && !plain) {
        const Color fold = scale(skin, fine ? 0.62 : 0.70);
        const double k = age * (fine ? 0.55 : 0.8), w = line * (0.5 + 0.5 * age);
        for (int i = 0; i < 3; ++i) if (age > 0.15 * i) stroke(m, std::fabs(q.z - (0.130 + 0.036 * i + 0.010 * det::cos(q.x * 20 + i))) + (ax > 0.17 - 0.02 * i ? 1 : 0), w, fold, k);
        for (int i = -1; i <= 1; ++i) {                                  // patas de gallo
            const double x = ax - f.eyeX - f.eyeW * 1.18;
            stroke(m, std::fabs(q.z - f.eyeZ + 0.004 - i * (0.010 + x * 0.35)) + (x < 0 || x > 0.050 ? 1 : 0), w * 0.9, fold, k);
        }
        const double t = (f.noseZ + 0.015 - q.z) / (f.noseZ - f.mouthZ + 0.035);     // de la nariz a la boca
        stroke(m, std::fabs(ax - (f.noseW * 1.25 + 0.085 * t - 0.020 * t * t)) + (t < 0 || t > 1 ? 1 : 0), w * 1.3, fold, k);
    }
    if (const double bags = std::max(b.get("ojeras"), age * 0.5); bags > 0.02) {
        const double e = (ax - f.eyeX) / f.eyeW, z = f.eyeZ - f.eyeW * (0.80 + 0.25 * (1 - e * e));
        if (std::fabs(e) < 0.95) { if (!plain) stroke(m, std::fabs(q.z - z), line, scale(skin, 0.66), 0.6 * bags); if (q.z > z && q.z < f.eyeZ) m.color = blend(m.color, {uint8_t(skin.r * 0.72), uint8_t(skin.g * 0.62), uint8_t(skin.b * 0.70)}, 0.35 * bags); }
    }
    if (s.blush > 0.02) {
        const double c1 = (ax - 0.185) / 0.095, c2 = (q.z - f.eyeZ + 0.125) / 0.055, in = 1 - c1 * c1 - c2 * c2;
        const Color red{uint8_t(std::min(255, skin.r + 10)), uint8_t(skin.g * 0.52), uint8_t(skin.b * 0.52)};
        if (in > 0) m.color = blend(m.color, red, s.blush * (fine ? 0.75 * sat(in * 1.6) : 0.45));
        if (!fine) for (int i = -1; i <= 1; ++i) stroke(m, std::fabs(ax - 0.185 - 0.042 * i - (q.z - f.eyeZ + 0.125) * 0.5) + (std::fabs(c2) > 0.62 ? 1 : 0), line, scale(red, 0.7), s.blush);
    }
    if (s.vein > 0.5) {                                                   // cruz de enfado en la sien
        const double x = std::fabs(q.x - 0.115) / 0.042, z = std::fabs(q.z - 0.165) / 0.042, d = x * z;
        if (x < 1 && z < 1 && d > 0.10 && d < 0.10 + 0.16) m.color = {206, 42, 44};
    }
}
Color water(bool fine, double t) { return fine ? blend({150, 200, 236}, {232, 246, 255}, t) : Color{178, 218, 244}; }
void paintDrops(const Face& s, const Skin::FaceMap& f, const Vec3& q, double px, bool fine, Color ink, Surface& m) {
    const double line = std::max(0.0032, px * 0.5);
    const auto drop = [&](double x, double z, double r) {                 // gota con la punta hacia arriba
        const double dx = q.x - x, dz = q.z - z, up = std::max(dz, 0.0), half = r * std::max(0.0, 1 - up / (r * 2.6));
        const double d = dz > 0 ? std::fabs(dx) - half : std::sqrt(dx * dx + dz * dz) - r;
        if (dz > r * 2.6 || d > line) return;
        if (d > 0) m.color = ink; else { m.color = dx < -r * 0.25 && std::fabs(dz) < r * 0.5 && dx > -r * 0.6 ? Color{255, 255, 255} : water(fine, sat(0.5 - dz / r)); m.shine = 0.7; }
    };
    if (s.sweat > 0.05) { drop(0.232, 0.010, 0.026 * (0.6 + 0.5 * s.sweat)); if (s.sweat > 0.6) { drop(-0.240, -0.045, 0.021 * s.sweat); drop(0.050, 0.150, 0.018 * s.sweat); } }
    if (s.tears > 0.05) {
        const double side = q.x >= 0 ? 1 : -1, x = std::fabs(q.x) - f.eyeX, top = f.eyeZ - f.eyeW * 0.42;
        if (s.tears <= 1) { drop(side * (f.eyeX + f.eyeW * 0.55), top - 0.030 - 0.020 * s.tears, 0.015 + 0.010 * s.tears); return; }
        const double w = 0.022 + 0.024 * (s.tears - 1), c = x - 0.012 - 0.10 * std::max(0.0, top - q.z) , d = std::fabs(c) - w;   // dos ríos por las mejillas
        if (q.z < top + 0.01 && q.z > -0.47 && d < line) {
            if (d > 0) m.color = ink;
            else { m.color = water(fine, 0.5 + 0.5 * det::sin(c * 260)); m.shine = 0.7; }
        }
    }
}
}  // namespace
void paintSkin(const Paint& P, const Vec3& rest, double pixel, bool fine, Surface& m) {
    const Skin::FaceMap& f = *P.map;
    const Body& b = *P.body;
    const Color skin = m.color;
    if (fine) m.color = scale(m.color, 1 + 0.05 * fbm(rest * 16, 3));
    if (P.ink)
        for (const Ink& k : *P.ink)
            if (!k.belt || k.bone == P.bone) applyInk(k, rest, pixel, fine, m);
    if (f.nippleR > 0 && !P.plain && rest.y < 0) {
        const double x = (std::fabs(rest.x) - f.nipple.x) / (f.nippleR * 1.15), z = (rest.z - f.nipple.z) / (f.nippleR * 0.90), d = std::sqrt(x * x + z * z);
        // Borde de abajo del pectoral, del esternón a la axila.
        static const double at[] = {0.08, 0.28, 0.56, 0.78, 0.88}, up[] = {-0.030, -0.078, -0.066, -0.005, 0.060};
        const double a = std::fabs(rest.x) / f.chestW;
        if (a > at[0] && a < at[4]) {
            int i = 0;
            while (i < 3 && a > at[i + 1]) ++i;
            const auto slope = [&](int k) { return k == 0 ? -0.42 : k == 4 ? 0.70 : (up[k + 1] - up[k - 1]) / (at[k + 1] - at[k - 1]); };
            const double h = at[i + 1] - at[i], t = (a - at[i]) / h, t2 = t * t, t3 = t2 * t;
            const double fold = (2 * t3 - 3 * t2 + 1) * up[i] + (t3 - 2 * t2 + t) * h * slope(i) + (3 * t2 - 2 * t3) * up[i + 1] + (t3 - t2) * h * slope(i + 1);
            const double s1 = ((3 * t2 - 4 * t + 1) * slope(i) + (3 * t2 - 2 * t) * slope(i + 1) + (6 * t2 - 6 * t) * (up[i] - up[i + 1]) / h) * f.span / f.chestW;
            const double off = (rest.z - f.ribZ - fold * f.span) / std::sqrt(1 + s1 * s1), wide = (0.0016 + 0.0022 * f.muscle) * ramp(at[0], 0.25, a) * ramp(at[4], 0.70, a);
            const double under = fine ? ramp(-0.020, 0, off) * (off < 0 ? 1 : 0) * 0.25 : 0;
            m.color = blend(m.color, scale(skin, fine ? 0.62 : 0.42), std::max(under, (0.55 + 0.4 * f.muscle) * std::clamp(0.5 + (wide - std::fabs(off)) / pixel, 0.0, 1.0) * (wide > 1e-4 ? 1 : 0)));
        }
        if (d < 1.6) m.color = blend(m.color, scale(skin, 0.72), 0.75 * ramp(1 + pixel / f.nippleR * 0.5, 1 - pixel / f.nippleR * 0.5, d));
    }
    const Vec3 q = (rest - f.center) * (1 / f.unit);
    if (std::fabs(q.x) > 0.5 || std::fabs(q.z) > 0.56 || q.y > 0.05) return;
    const Face& s = *P.face;
    const double px = pixel / f.unit;                 // un píxel, en altos de cabeza
    const Color ink = fine ? Color{52, 34, 30} : Color{38, 28, 28}, hair = b.color("pelo");
    const double side = q.x >= 0 ? 1 : -1, ax = std::fabs(q.x);   // +X es la izquierda del personaje
    const double fem = b.get("sexo");
    if (fine) {  // rubor en mejillas, nariz y orejas
        const double c1 = (ax - 0.19) / 0.09, c2 = (q.z + 0.13) / 0.075;
        double red = std::max(0.0, 1 - c1 * c1 - c2 * c2) * (0.07 + 0.15 * std::max(fem, b.get("edad") < 14 ? 1.0 : 0.0));
        red = std::max(red, 0.20 * ramp(0.05, 0.0, std::fabs(q.x)) * ramp(-0.36, -0.42, q.y) * ramp(0.07, 0.02, std::fabs(q.z - f.noseZ - 0.02)));
        m.color = blend(m.color, {uint8_t(std::min(255, skin.r + 6)), uint8_t(skin.g * 0.72), uint8_t(skin.b * 0.70)}, red);
    }
    if (const double beard = b.get("barba"); beard > 0) {
        const double low = ramp(f.mouthZ + 0.085, f.mouthZ + 0.045, q.z), jaw = ramp(-0.14, -0.20, q.z) * ramp(0.17, 0.24, ax + 0.25 * ramp(-0.2, -0.42, q.z));
        const double grain = 0.75 + (fine ? 0.35 * noise3(rest * 420) * sat(1.6 - pixel / 0.0014) : 0);
        m.color = blend(m.color, hair, beard * 0.85 * grain * std::max(low, jaw) * ramp(-0.54, -0.44, q.z + 0.0) * (std::fabs(q.x) < 0.30 ? 1 : 0.6));
    }
    if (const double fr = b.get("pecas"); fr > 0 && q.y < -0.15) {
        const double g = 0.024, cx = std::floor(q.x / g), cz = std::floor(q.z / g);
        const double dx = q.x / g - cx - 0.2 - 0.6 * cell(cx, cz), dz = q.z / g - cz - 0.2 - 0.6 * cell(cz, cx + 7);
        if (dx * dx + dz * dz < 0.045 && cell(cx + 3, cz) < 0.7 * fr && std::fabs(q.z + 0.10) < 0.10 && ax < 0.27) m.color = blend(m.color, {150, 90, 55}, 0.55);
    }
    if (q.y > -0.10) return;
    paintSigns(b, s, f, q, px, fine, skin, P.plain, m);
    if (P.plain) { paintDrops(s, f, q, px, fine, ink, m); return; }
    // Cejas.
    {
        const double w = f.eyeW * 1.42, e = (ax - f.eyeX + 0.004) / w;   // -1 junto a la nariz, +1 en la sien
        const double lift = s.browLift + (side < 0 ? s.browLiftR : 0);
        const int shape = int(b.get("cejas_forma") + 0.5);
        const double form = shape == 1 ? 0.017 * e * e - 0.004 : shape == 2 ? 0.010 - 0.022 * e * e : shape == 3 ? (e < 0.25 ? 0.030 * (e + 0.35) : 0.018 - 0.045 * (e - 0.25)) : shape == 4 ? -0.020 * e : 0;
        const double z = f.browZ + eyeShape(int(b.get("ojos_forma") + 0.5)).lift + form + 0.026 * lift + 0.030 * s.browTilt * e + 0.012 - 0.018 * e * e + 0.006 * e;
        const double t = 0.0145 * b.get("cejas") * (1 - 0.35 * fem) * (1 - 0.45 * std::max(e, 0.0)) * (1 - ramp(0.80, 1.0, std::fabs(e)));
        double d = std::fabs(q.z - z) - std::max(t, px * 0.45) * (std::fabs(e) < 1 ? 1 : 0);
        if (fine) d += 0.004 * noise3({q.x * 160, q.z * 60, 2});
        if (std::fabs(e) < 1 && d < 0) m.color = fine ? blend(m.color, scale(hair, 0.75), 0.88) : scale(hair, 0.8);
    }
    // Ojos.
    {
        const EyeShape E = eyeShape(int(b.get("ojos_forma") + 0.5));
        const double e = side * (q.x - side * f.eyeX) / f.eyeW, v = (q.z - f.eyeZ) / f.eyeW - E.tilt * e;
        const int state = int(b.get(side > 0 ? "ojo_izq" : "ojo_der") + 0.5);   // 1 cerrado, 2 falta, 3 ciego
        const double open = state == 1 || state == 2 ? 0 : (side > 0 ? s.eyeL : s.eyeR) * (1 - 0.55 * b.get("parpado")), base = std::max(0.0, 1 - e * e), room = E.round > 0 ? base + (std::sqrt(base) - base) * E.round : base;
        const double up = -0.10 + (E.up * room + 0.05) * open, lo = -0.10 - E.lo * room * std::min(open, 1.15) * (1 - s.smile) + 0.22 * s.smile * room * std::min(open, 1.0);
        const double lash = b.get("pestanas"), line = std::max(0.060 + 0.035 * fem * std::min(lash, 1.0) + 0.045 * std::max(lash - 1, 0.0) + 0.03 * e, px / f.eyeW * 0.55);
        const bool symbol = s.mark > 0.5 && state == 0;
        if (symbol) {                                                       // ojos de historieta
            const int kind = int(s.mark + 0.5);
            const double x = side * e, z = (q.z - f.eyeZ) / f.eyeW, rr = std::sqrt(x * x + z * z);
            if (kind == 1) {                                                // espiral de mareo
                if (rr < 1.05) {
                    const double turn = rr / 0.30 - side * det::atan2(z, x) / (2 * kPi), w = std::fabs(turn - std::floor(turn + 0.5));
                    m.color = rr > 0.97 || w < std::max(0.17, px / f.eyeW * 1.2) ? ink : Color{250, 249, 246};
                }
            } else if (kind == 2) { if (heart(x * 0.80, z * 0.80 + 0.10)) { m.color = heart(x * 0.98, z * 0.98 + 0.12) ? Color{232, 52, 84} : ink; if ((x + 0.36) * (x + 0.36) + (z - 0.42) * (z - 0.42) < 0.022) m.color = {255, 255, 255}; m.shine = 0.4; } }
            else if (kind == 3) { if (star(x, z, 1.30)) m.color = star(x, z, 1.02) ? Color{255, 206, 60} : ink; }
            else if (kind == 4) {                                           // apretados: > <
                const double d = std::fabs(std::fabs(z) - 0.62 * (0.75 + e)) ;
                if (std::fabs(e) < 0.80 && d < std::max(0.13, px / f.eyeW * 0.8)) m.color = ink;
            } else if (rr < 0.30) m.color = ink;                            // un punto
        }
        const auto sight = [&] {
        if (std::fabs(e) < 1.0 && open > 0.08 && v < up && v > lo) {
            Color c{244, 242, 238};
            if (fine) c = scale(c, 0.80 + 0.20 * ramp(up, up - 0.35, v) - 0.10 * e * e);
            const double gx = s.gazeX * 0.36 * side, gy = s.gazeY * 0.22 + 0.06, dx = e - gx, dy = v - gy, r = std::sqrt(dx * dx + dy * dy);
            const Color iris = state == 3 ? Color{206, 212, 214} : b.color("ojos");
            const double k = 0.44 / E.iris, ri = E.tall != 1 ? std::sqrt(dx * dx + (dy - 0.10) * (dy - 0.10) / (E.tall * E.tall)) * k : r * k;
            if (ri < 0.44) c = ri > 0.37 ? scale(iris, 0.45) : fine ? scale(iris, 0.75 + 0.65 * sat(0.5 - dy * k)) : iris;
            if (ri < 0.19 * s.pupil && state != 3) c = {18, 14, 16};
            const double hx = (dx * side) * k + 0.15, hy = (E.tall != 1 ? (dy - 0.10) / E.tall : dy) * k - 0.17;
            if (hx * hx + hy * hy < 0.0115) c = {255, 255, 255};
            if (E.tall != 1) {                                              // segundo brillo y tono claro abajo
                const double lx = hx - 0.29, ly = hy + 0.36;
                if (ri < 0.36 && ri > 0.20 && hy < -0.22) c = blend(c, {255, 255, 255}, 0.28);
                if (lx * lx + ly * ly < 0.0048) c = {255, 255, 255};
            }
            m.color = c;
            m.shine = 0.5;
        }
        if (state == 2 && std::fabs(e) < 1.1 && std::fabs(v + 0.05) < 0.62) m.color = blend(m.color, scale(skin, 0.55), 0.55 * (1 - ramp(0.5, 1.1, std::fabs(e))));  // cuenca hundida
        const double edge = open > 0.08 ? up : -0.10 - (0.14 - 0.62 * s.smile) * room;
        if (lash > 1.05 && open > 0.08 && e > -0.1 && e < 1.15) {           // pestañas sueltas
            const double top = -0.10 + (E.up * std::max(0.0, 1 - e * e) + 0.05) * open, n = (e + 0.1) / 0.27, along = n - std::floor(n) - 0.45 - (v - top) * 0.9;
            if (v > top && v < top + 0.36 * (lash - 1) * (0.5 + e) && std::fabs(along) < 0.17) m.color = ink;
        }
        if (std::fabs(e) < 1.06 + 0.12 * fem * (e > 0) && v > edge - line * 0.4 && v < edge + line * (std::fabs(e) < 1 ? 1 : 0.6)) m.color = ink;
        else if (E.round > 0.6 && std::fabs(e) < 1 && open > 0.08 && std::fabs(v - lo) < std::max(0.035, px / f.eyeW * 0.5)) m.color = ink;
        else if (fine && std::fabs(e) < 0.95 && open > 0.08 && std::fabs(v - lo) < 0.045) m.color = blend(m.color, ink, 0.35);
        else if (std::fabs(e) < 0.9 && open > 0.3 && std::fabs(v - up - 0.17) < 0.022 && px / f.eyeW < 0.12) m.color = blend(m.color, ink, 0.45);  // pliegue
        if (fine && open > 0.08 && v > up && v < up + 0.30 && std::fabs(e) < 1) m.color = blend(m.color, scale(skin, 0.70), 0.35 + 0.25 * fem);
        };
        if (!symbol) sight();
    }
    // Nariz: solo los orificios; el resto lo da el relieve.
    {
        const double dx = (ax - f.noseW * 0.62) / (f.noseW * 0.40), dz = (q.z - f.noseZ + 0.008) / 0.0085;
        if (dx * dx + dz * dz < 1 && q.y < -0.33) m.color = blend(skin, ink, 0.75);
    }
    // Boca. La mandíbula baja sola: aquí solo se colorea.
    {
        const double w = f.mouthW * s.mouthWidth * (1 - 0.15 * s.mouthOpen), e = q.x / w, room = std::max(0.0, 1 - e * e);
        const double mid = f.mouthZ + 0.032 * s.mouthCurve * (e * e - 0.45) + 0.024 * s.mouthSkew * e * (0.4 + 0.6 * e * (s.mouthSkew > 0 ? 1 : -1)) + 0.011 * s.mouthWave * det::sin(e * 7.5) * (std::fabs(e) < 1 ? 1 : 0);
        const double hi = mid + 0.022 * s.mouthOpen * room, lo = mid - (0.040 * s.mouthOpen + 0.020 * s.teeth) * std::sqrt(room);
        const double lip = 0.020 * b.get("labios") * (0.75 + 0.35 * fem), line = std::max(0.0042, px * 0.5);
        if (std::fabs(e) < 1 && s.mouthOpen + s.teeth > 0.03 && q.z < hi && q.z > lo) {
            m.color = {74, 22, 26};
            const double t = (hi - q.z) / std::max(hi - lo, 1e-6);
            if (s.teeth > 0.3 && s.mouthOpen < 0.25) m.color = std::fabs(t - 0.5) < 0.05 ? Color{190, 184, 176} : Color{246, 243, 236};
            else if (t < 0.30) m.color = {246, 243, 236};
            else if (t > 0.70 && s.teeth > 0.3) m.color = {240, 236, 228};
            else if (t > 0.55 && std::fabs(e) < 0.6) m.color = {196, 92, 96};
            if (s.fangs > 0.5) {                                            // colmillos
                const double x = (std::fabs(e) - 0.52) / 0.13, down = 0.034 * (1 - std::fabs(x));
                if (std::fabs(x) < 1 && hi - q.z < down) m.color = {250, 247, 240};
                else if (std::fabs(x) < 1.25 && hi - q.z < down + 0.004) m.color = blend(m.color, ink, 0.6);
            }
            m.shine = 0.2;
        } else if (std::fabs(e) < 1.05 && q.z < hi + line && q.z > lo - line) m.color = blend(skin, ink, 0.85);
        else if (std::fabs(e) < 1 && ((q.z >= hi && q.z < hi + lip * 0.8 * std::sqrt(room) * (1 - 0.25 * ramp(0.12, 0, std::fabs(e)))) || (q.z <= lo && q.z > lo - lip * room)))
            m.color = blend(m.color, b.color("labios"), fine ? 0.35 + 0.45 * fem : 0.25 + 0.6 * fem);
        if (s.fangs > 0.5 && s.mouthOpen + s.teeth <= 0.03) {               // con la boca cerrada asoman las puntas
            const double x = (std::fabs(e) - 0.55) / 0.12, d = mid - q.z;
            if (std::fabs(x) < 1.3 && d > 0 && d < 0.030 * (1.15 - std::fabs(x))) m.color = std::fabs(x) < 1 && d < 0.026 * (1 - std::fabs(x)) ? Color{250, 247, 240} : ink;
        }
        if (s.tongue > 0.05) {                                              // lengua fuera
            const double x = (q.x - 0.018 * (s.mouthSkew >= 0 ? 1 : -1)) / (0.040 + 0.006 * s.tongue), top = mid - 0.004, end = lo - 0.020 - 0.075 * s.tongue;
            const double t = sat((top - q.z) / std::max(top - end, 1e-6)), half = t < 0.6 ? 1 : std::sqrt(std::max(0.0, 1 - (t - 0.6) * (t - 0.6) / 0.16));
            if (q.z < top && q.z > end - line && std::fabs(x) < half + line / 0.045) {
                m.color = q.z < end || std::fabs(x) > half ? ink : std::fabs(x) < std::max(0.05, px * 14) && t < 0.75 ? Color{176, 66, 78} : Color{224, 108, 116};
                m.shine = 0.4;
            }
        }
    }
    paintDrops(s, f, q, px, fine, ink, m);
}
}  // namespace art
