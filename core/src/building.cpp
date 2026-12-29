#include "artcore/i18n.hpp"
#include "artcore/building.hpp"
#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>
#include <unordered_set>
#include "artcore/project.hpp"
#include "nature.hpp"
namespace art {
namespace {
constexpr double kWall = 0.2;
[[noreturn]] void bad(const std::string& m) { throw std::runtime_error("edificio: " + m); }
using Loop = std::vector<Flat>;

// Contornos convexos: puertas y ventanas rectas, en arco o redondas.
enum class Top { Flat, Arch, Round };
Loop loopOf(Top top, double w, double h, double inset = 0) {
    const double a = -w / 2 + inset, b = w / 2 - inset, z0 = inset, z1 = h - inset, r = (b - a) / 2;
    Loop out;
    const auto arc = [&](double cz, double rz, double from, double to, int n) {
        for (int i = 0; i <= n; ++i) {
            const auto [s, c] = det::sincos(kPi * (from + (to - from) * i / n));
            out.push_back({(a + b) / 2 + r * c, cz + rz * s});
        }
    };
    if (top == Top::Round) { arc((z0 + z1) / 2, (z1 - z0) / 2, 0, 2, 24); out.pop_back(); return out; }
    out = {{a, z0}, {b, z0}};
    if (top == Top::Flat) { out.push_back({b, z1}); out.push_back({a, z1}); return out; }
    const double rise = std::min(r, (z1 - z0) * 0.6);
    arc(z1 - rise, rise, 0, 1, 12);
    return out;
}
// Lo que queda de un contorno convexo a un lado de una recta vertical u horizontal.
Loop cutLoop(const Loop& in, bool vertical, double at, bool keepLess) {
    Loop out;
    const auto side = [&](const Flat& p) { const double v = (vertical ? p.x : p.z) - at; return keepLess ? -v : v; };
    for (size_t i = 0; i < in.size(); ++i) {
        const Flat &a = in[i], &b = in[(i + 1) % in.size()];
        const double u = side(a), v = side(b);
        if (u >= 0) out.push_back(a);
        if ((u > 0 && v < 0) || (u < 0 && v > 0)) { const double t = u / (u - v); out.push_back({a.x + (b.x - a.x) * t, a.z + (b.z - a.z) * t}); }
    }
    return out;
}
Loop shift(Loop l, double x, double z) { for (Flat& p : l) { p.x += x; p.z += z; } return l; }
double areaOf(const Loop& l) {
    double s = 0;
    for (size_t i = 0, j = l.size() - 1; i < l.size(); j = i++) s += l[j].x * l[i].z - l[i].x * l[j].z;
    return std::fabs(s) / 2;
}
// Letras de palo para los rótulos, en una cuadrícula de 4 x 6: cada par de puntos es un trazo.
const std::map<char32_t, const char*>& letters() {
    static const std::map<char32_t, const char*> m = {
        {U'A', "0026 2640 1232"}, {U'B', "0006 0636 0333 0030 3633 3330"}, {U'C', "4606 0600 0040"}, {U'D', "0006 0636 3644 4442 4230 3000"}, {U'E', "4606 0600 0040 0333"},
        {U'F', "4606 0600 0333"}, {U'G', "4606 0600 0040 4043 4323"}, {U'H', "0006 4046 0343"}, {U'I', "2026"}, {U'J', "4641 4130 3010 1001"}, {U'K', "0006 0246 1340"},
        {U'L', "0600 0040"}, {U'M', "0006 0623 2346 4640"}, {U'N', "0006 0640 4046"}, {U'O', "0006 0646 4640 4000"}, {U'P', "0006 0646 4643 4303"}, {U'Q', "0006 0646 4640 4000 2240"},
        {U'R', "0006 0646 4643 4303 2340"}, {U'S', "4606 0603 0343 4340 4000"}, {U'T', "0646 2620"}, {U'U', "0600 0040 4046"}, {U'V', "0620 2046"}, {U'W', "0610 1023 2330 3046"},
        {U'X', "0046 0640"}, {U'Y', "0623 4623 2320"}, {U'Z', "0646 4600 0040"}, {U'0', "0006 0646 4640 4000 0046"}, {U'1', "1526 2620"}, {U'2', "0646 4643 4303 0300 0040"},
        {U'3', "0646 4640 4000 0343"}, {U'4', "0603 0343 4640"}, {U'5', "4606 0603 0343 4340 4000"}, {U'6', "4606 0600 0040 4043 4303"}, {U'7', "0646 4620"}, {U'8', "0006 0646 4640 4000 0343"},
        {U'9', "4303 0306 0646 4640 4000"}, {U'-', "1333"}, {U'.', "2021"}, {U'&', "4006 0626 2600 0040"}, {U' ', ""}};
    return m;
}
std::u32string decode(const std::string& s) {
    std::u32string out;
    for (size_t i = 0; i < s.size();) {
        const uint8_t c = uint8_t(s[i]);
        const int n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
        char32_t v = n == 1 ? c : char32_t(c & (0xFF >> (n + 1)));
        for (int k = 1; k < n && i + size_t(k) < s.size(); ++k) v = (v << 6) | (uint8_t(s[i + size_t(k)]) & 63);
        if ((v >= U'a' && v <= U'z') || (v >= 0xE0 && v <= 0xFE)) v -= 32;
        out.push_back(v);
        i += size_t(n);
    }
    return out;
}

class Builder {
public:
    explicit Builder(const Building& b) : b_(b) {}
    std::vector<Node> run();
    std::vector<Node> room();

private:
    struct Volume {                                                    // cuerpo rectangular
        std::string tag;                                               // "", "ala izquierda"...
        double x, y, w, d, z;                                          // centro en planta y suelo
        int first, floors;                                             // pisos que contiene
        double openFrom = 0, openTo = 0;                               // tramo del frente sin huecos (lo tapa otro cuerpo)
        bool front = true, back = true, left = true, right = true;
        bool doors = true;
        bool ridgeFront = false;                                       // el hastial mira a la calle
        bool top = true;                                               // lleva el tejado
    };
    struct Hole { double x, z, w, h; Top top; };

    double p(const char* k) const { return b_.get(k); }
    int n(const char* k) const { return int(b_.get(k) + 0.5); }
    Id put(Id parent, const std::string& name, const Vec3& pos, const Shape& shape, const char* part, const Quat& rot = {}, bool join = false) {
        Node k;
        k.parent = parent;
        std::string free = name;
        for (int i = 2; !used_.insert(free).second; ++i) free = name + " (" + std::to_string(i) + ")";
        k.name = free;
        k.local = {rot, pos};
        k.shape = shape;
        k.made = true;
        k.joinOutline = join;
        if (part) {
            k.color = b_.color(part);
            k.pattern = b_.pattern(part);
            if (std::string(part) == "cristal") k.shine = 0.55;
            if (room_ && k.pattern == "damero" && k.color.r + k.color.g + k.color.b > 380) k.second = {uint8_t(k.color.r * 0.55), uint8_t(k.color.g * 0.58), uint8_t(k.color.b * 0.62)};
            else if (room_) k.second = {uint8_t(255 - (255 - k.color.r) / 4), uint8_t(255 - (255 - k.color.g) / 4), uint8_t(255 - (255 - k.color.b) / 4)};
        }
        out_.push_back(std::move(k));
        return Id(out_.size());
    }
    // Detalle fino: sin línea propia, para que de lejos no se vuelva una mancha negra.
    void plain() { out_.back().inked = false; }
    Id group(Id parent, const std::string& name, const Vec3& pos, const Quat& rot = {}) { return put(parent, name, pos, {}, nullptr, rot); }
    static Shape box(double x, double y, double z) { return {ShapeType::Box, {x, y, z}, 4, {}}; }
    static Shape panel(Contours c, double t) { return {ShapeType::Slab, {1, t, 1}, 4, std::make_shared<const Contours>(std::move(c))}; }
    static Quat turn(double deg) { return Quat::euler(0, 0, rad(deg)); }

    void window(Id wall, const std::string& name, const Hole& h);
    void door(Id wall, const std::string& name, const Hole& h, bool main);
    void garage(Id wall, const std::string& name, const Hole& h);
    std::vector<Hole> openings(Id wall, const std::string& face, const Volume& v, double width, double from, double to, int windows, int doors, int garages);
    void facade(const Volume& v, const std::string& face, const Vec3& pos, double deg, double width, double full, bool gable, double shedL, double shedR, double skipA, double skipB, int windows, int doors, int garages);
    void volume(const Volume& v);
    void roof(const Volume& v);
    void round();
    void tower(double x, double y, const std::string& tag, bool entrance);
    void porch(double w, double d);
    void stairs(Id parent, const std::string& name, const Vec3& at, double w);
    void signs(double w, double d, double top);
    void cross(Id parent, const Vec3& at, double size, const char* part);
    void railing(Id parent, const std::string& name, const Vec3& at, double w, const Quat& rot = {});

    const Building& b_;
    std::vector<Node> out_;
    std::set<std::string> used_;
    void curtain(Id wall, const std::string& name, const Hole& h);
    bool room_ = false;                                                // por dentro: el lado -Y de cada pared mira a la habitación
    double fh_ = 2.8, base_ = 0.3, w_ = 8, d_ = 6;
    Id house_ = 0;
};

void Builder::window(Id wall, const std::string& name, const Hole& h) {
    const Id g = group(wall, name, {h.x, 0, h.z});
    const double rim = 0.07;
    const Id frame = put(g, name + " · marco", {0, -0.02, 0}, panel({shift(loopOf(h.top, h.w + 2 * rim, h.h + 2 * rim), 0, -rim), loopOf(h.top, h.w, h.h)}, 0.1), "marco");
    if (h.top != Top::Round && p("alfeizar") > 0.5) put(frame, name + " · alféizar", {0, -0.03, -rim - 0.06}, box(h.w + 0.3, 0.16, 0.08), "marco", {}, true);
    const auto it = b_.open.find(name);
    const double open = std::clamp(it != b_.open.end() ? it->second : p("ventanas_abiertas"), 0.0, 1.0);
    const int grid = n("cruceta");
    const double bar = 0.045;
    const auto leaf = [&](const std::string& tag, const Loop& shape, Id parent, double dx) {
        double x0 = 1e9, x1 = -1e9, z1 = 0;
        for (const Flat& q : shape) { x0 = std::min(x0, q.x); x1 = std::max(x1, q.x); z1 = std::max(z1, q.z); }
        const bool half = x1 - x0 < h.w * 0.75;
        const int cols = grid == 0 ? 1 : grid == 1 ? (half ? 1 : 2) : std::max(half ? 1 : 2, int((x1 - x0) / 0.32 + 0.5)), rows = grid == 0 ? 1 : grid == 1 ? 2 : std::max(2, int(z1 / 0.36 + 0.5));
        Contours c{shift(shape, dx, 0)};
        for (int i = 0; i < cols; ++i)
            for (int j = 0; j < rows; ++j) {
                Loop q = shape;                       // cada cristal: la celda recortada con la forma de la hoja
                const double a = x0 + (x1 - x0) * i / cols, e = x0 + (x1 - x0) * (i + 1) / cols, lo = z1 * j / rows, hi = z1 * (j + 1) / rows;
                q = cutLoop(cutLoop(cutLoop(cutLoop(q, true, a + (i ? bar / 2 : bar), false), true, e - (i + 1 < cols ? bar / 2 : bar), true), false, lo + (j ? bar / 2 : bar), false), false, hi - (j + 1 < rows ? bar / 2 : bar), true);
                if (h.top != Top::Flat && q.size() > 2) {  // separa el cristal del borde curvo
                    double mx = 0, mz = 0;
                    for (const Flat& v : q) { mx += v.x; mz += v.z; }
                    mx /= double(q.size()); mz /= double(q.size());
                    for (Flat& v : q) { v.x = mx + (v.x - mx) * 0.93; v.z = mz + (v.z - mz) * 0.95; }
                }
                if (q.size() > 2 && areaOf(q) > 0.002) c.push_back(shift(q, dx, 0));
            }
        put(parent, name + " · hoja" + tag, {0, 0.07, 0}, panel(std::move(c), 0.05), "marco");
        if (tag.empty()) plain();
        if (room_) return;                              // desde dentro se ve la calle
        put(parent, name + " · cristal" + tag, {0, 0.09, 0}, panel({shift(shape, dx, 0)}, 0.012), "cristal");
        plain();
    };
    const Loop whole = loopOf(h.top, h.w - 0.01, h.h - 0.01);
    if (open <= 0 || h.top == Top::Round) leaf("", whole, g, 0);
    else {
        const Id a = group(g, name + " · giro izq", {-h.w / 2, 0.02, 0}, turn(open * 95)), c = group(g, name + " · giro der", {h.w / 2, 0.02, 0}, turn(open * -95));
        leaf(" izq", cutLoop(whole, true, 0, true), a, h.w / 2);
        leaf(" der", cutLoop(whole, true, 0, false), c, -h.w / 2);
    }
    if (h.top == Top::Round) return;
    if (n("contraventanas")) {
        const double cw = std::min(h.w / 2 * 0.95, 0.65);
        put(g, name + " · contraventana izq", {-h.w / 2 - rim, -0.05, 0}, panel({shift(loopOf(Top::Flat, cw, h.h), -cw / 2, 0)}, 0.04), "contraventana", turn(12));
        put(g, name + " · contraventana der", {h.w / 2 + rim, -0.05, 0}, panel({shift(loopOf(Top::Flat, cw, h.h), cw / 2, 0)}, 0.04), "contraventana", turn(-12));
    }
    if (n("rejas")) {
        const double rw = h.w + 0.2, rh = h.h + 0.2;
        Contours c{shift(loopOf(Top::Flat, rw, rh), 0, 0)};
        const int k = std::max(3, int(rw / 0.13));
        for (int i = 0; i < k; ++i)
            for (int j = 0; j < 2; ++j) {
                const double a = -rw / 2 + rw * i / k + 0.012, e = -rw / 2 + rw * (i + 1) / k - 0.012, lo = rh * j / 2 + 0.015, hi = rh * (j + 1) / 2 - 0.015;
                c.push_back({{a, lo}, {e, lo}, {e, hi}, {a, hi}});
            }
        put(g, name + " · reja", {0, -0.2, -0.1}, panel(std::move(c), 0.02), "hierro");
        plain();
        for (const double sx : {-1.0, 1.0}) for (const double z : {0.0, rh - 0.03}) put(g, name + " · anclaje", {sx * (rw / 2 - 0.02), -0.1, z - 0.1}, box(0.03, 0.2, 0.03), "hierro", {}, true), plain();
    }
}

void Builder::door(Id wall, const std::string& name, const Hole& h, bool main) {
    const Id g = group(wall, name, {h.x, 0, h.z});
    const double rim = 0.11;
    put(g, name + " · marco", {0, -0.03, 0}, panel({loopOf(h.top, h.w + 2 * rim, h.h + rim), loopOf(h.top, h.w, h.h)}, 0.16), "marco");
    const auto it = b_.open.find(name);
    const double open = std::clamp(it != b_.open.end() ? it->second : p("puertas_abiertas"), 0.0, 1.0);
    const int kind = main ? n("puerta") : 0;
    if (kind == 3) return;                                              // hueco sin hoja
    const Loop whole = loopOf(h.top, h.w - 0.01, h.h - 0.005);
    const auto leaf = [&](const std::string& tag, const Loop& shape, double hinge, double sign) {
        const Id a = group(g, name + " · giro" + tag, {hinge, 0.03, 0}, turn(open * 105 * sign));
        double x0 = 1e9, x1 = -1e9;
        for (const Flat& q : shape) { x0 = std::min(x0, q.x); x1 = std::max(x1, q.x); }
        if (kind == 2) {                                                // cristal con marco
            Loop pane = cutLoop(cutLoop(cutLoop(loopOf(h.top, h.w - 0.15, h.h - 0.09), true, x0 + 0.07, false), true, x1 - 0.07, true), false, 0.12, false);
            put(a, name + " · hoja" + tag, {0, 0.02, 0}, panel({shift(shape, -hinge, 0), shift(pane, -hinge, 0)}, 0.05), "puerta");
            if (!room_) put(a, name + " · cristal" + tag, {0, 0.04, 0}, panel({shift(pane, -hinge, 0)}, 0.012), "cristal", {}, true);
        } else {
            put(a, name + " · hoja" + tag, {0, 0.02, 0}, panel({shift(shape, -hinge, 0)}, 0.06), "puerta");
            if (n("cuarterones"))
                for (const auto& [lo, hi] : {std::pair{0.10, 0.42}, std::pair{0.50, h.top == Top::Flat ? 0.92 : 0.70}})
                    put(a, name + " · cuarterón" + tag, {(x0 + x1) / 2 - hinge, 0.005, h.h * lo}, box((x1 - x0) * 0.68, 0.03, h.h * (hi - lo)), "puerta", {}, true);
        }
        const double grip = sign > 0 ? x1 - 0.09 : x0 + 0.09;
        put(a, name + " · tirador" + tag, {grip - hinge, -0.03, std::min(1.0, h.h * 0.48)}, kind == 2 ? box(0.03, 0.04, 0.35) : Shape{ShapeType::Sphere, {0.035, 0.035, 0.035}, 12, {}}, "hierro");
    };
    if (h.w > 1.35 || kind == 1 || kind == 2) {
        leaf(" izq", cutLoop(whole, true, 0, true), -h.w / 2, 1);
        leaf(" der", cutLoop(whole, true, 0, false), h.w / 2, -1);
    } else leaf("", whole, -h.w / 2, 1);
}

void Builder::garage(Id wall, const std::string& name, const Hole& h) {
    const Id g = group(wall, name, {h.x, 0, h.z});
    put(g, name + " · marco", {0, -0.03, 0}, panel({loopOf(h.top, h.w + 0.36, h.h + 0.18), loopOf(h.top, h.w, h.h)}, 0.14), "marco");
    const auto it = b_.open.find(name);
    const double open = std::clamp(it != b_.open.end() ? it->second : p("garajes_abiertos"), 0.0, 1.0), rest = h.h * (1 - 0.94 * open);
    // La puerta se enrolla hacia arriba: baja menos cuanto más abierta.
    const int rows = std::max(1, int(rest / 0.6 + 0.5));
    for (int i = 0; i < rows; ++i) {
        const double z = h.h - rest + rest * i / rows, high = rest / rows;
        Contours c{loopOf(Top::Flat, h.w - 0.01, high - 0.015)};
        const bool glass = i == rows - 2 && high > 0.4;
        const int k = std::max(2, int(h.w / 0.75));
        if (glass) for (int j = 0; j < k; ++j) { const double a = -h.w / 2 + h.w * j / k + 0.09, e = a + h.w / k - 0.18; c.push_back({{a, 0.11}, {e, 0.11}, {e, high - 0.12}, {a, high - 0.12}}); }
        put(g, name + " · lama " + std::to_string(i + 1), {0, 0.05, z}, panel(std::move(c), 0.05), "porton");
        if (glass) put(g, name + " · cristal", {0, 0.07, z}, panel({loopOf(Top::Flat, h.w - 0.02, high - 0.02)}, 0.012), "cristal", {}, true);
    }
}

// Reparte puertas y ventanas por igual en un tramo de fachada. Si no caben, quita ventanas.
std::vector<Builder::Hole> Builder::openings(Id wall, const std::string& face, const Volume& v, double width, double from, double to, int windows, int doors, int garages) {
    std::vector<Hole> holes;
    (void)width;
    const double length = to - from;
    if (length < 0.6) return holes;
    const Top arch = n("ventana") == 1 ? Top::Arch : n("ventana") == 2 ? Top::Round : Top::Flat;
    const bool mainFace = room_ || face.find("frente") != std::string::npos;
    std::vector<double> centers;                                        // de la planta baja, para alinear las de arriba
    for (int f = v.first; f < v.first + v.floors; ++f) {
        const double z = (f - v.first) * fh_;
        struct Item { char kind; double w; };
        std::vector<Item> items;
        int d = f == 0 && v.doors ? doors : 0, g = f == 0 && v.doors ? garages : 0;
        const double ww = std::min(p("ventana_ancho"), length - 0.4), dw = std::min(p("puerta_ancho"), length - 0.3), gw = std::min(p("garaje_ancho"), (length - 0.3 * (g + 1)) / std::max(1, g));
        int count = windows + (f == 0 ? 0 : (doors + garages) * (v.doors || v.first > 0 ? 1 : 0));
        const auto total = [&] { return count * ww + d * dw + g * gw + 0.22 * (count + d + g + 1); };
        while (total() > length && count + d + g > 0) --(count > 0 ? count : d > 1 || (d > 0 && !g) ? d : g > 0 ? g : d);
        for (int i = 0; i < g; ++i) items.push_back({'g', gw});
        const int first = room_ && n("puerta_sitio") ? (n("puerta_sitio") == 1 ? 0 : count) : (count + 1) / 2;
        for (int i = 0; i < first; ++i) items.push_back({'v', ww});
        for (int i = 0; i < d; ++i) items.push_back({'p', dw});
        for (int i = first; i < count; ++i) items.push_back({'v', ww});
        double used = 0;
        for (const Item& i : items) used += i.w;
        // En una habitación, las puertas pueden ir pegadas a un rincón y las ventanas se reparten el resto.
        const int corner = room_ && d > 0 ? n("puerta_sitio") : 0;
        const double pinned = corner ? d * (dw + 0.3) : 0, gap = (length - pinned - used + (corner ? d * dw : 0)) / double(corner ? count + 1 : int(items.size()) + 1);
        double x = from + gap + (corner == 1 ? pinned : 0), pin = corner == 1 ? from + 0.15 : to - pinned + 0.15;
        std::vector<double> at;
        for (const Item& i : items) {
            if (corner && i.kind == 'p') { at.push_back(pin + i.w / 2); pin += i.w + 0.3; continue; }
            at.push_back(x + i.w / 2); x += i.w + gap;
        }
        if (f == v.first) centers = at;
        else if (centers.size() == at.size()) at = centers;
        int nv = 0, np = 0, ng = 0;
        for (size_t i = 0; i < items.size(); ++i) {
            const char k = items[i].kind;
            const std::string tail = " " + face + (f ? " piso " + std::to_string(f + 1) : "") + " ";
            if (k == 'v') {
                const double h = std::min(p("ventana_alto"), fh_ - 0.35), sill = std::clamp(p("ventana_altura"), 0.05, fh_ - 0.25 - h);
                const Hole hole{at[i], z + sill, ww, arch == Top::Round ? ww : h, arch};
                window(wall, "ventana" + tail + std::to_string(++nv), hole);
                if (room_ && n("cortinas")) curtain(wall, "cortina" + tail + std::to_string(nv), hole);
                holes.push_back(hole);
                if (f > 0 && !room_ && mainFace && n("balcon") == 1) {
                    const std::string name = "balcón" + tail + std::to_string(nv);
                    const Id b = put(wall, name, {at[i], -0.45, z + 0.02}, box(ww + 0.5, 0.9, 0.12), "detalle");
                    railing(b, name + " · baranda", {0, -0.43, 0.12}, ww + 0.5);
                    railing(b, name + " · baranda izq", {-ww / 2 - 0.23, 0, 0.12}, 0.86, turn(-90));
                    railing(b, name + " · baranda der", {ww / 2 + 0.23, 0, 0.12}, 0.86, turn(90));
                }
            } else {
                const bool gar = k == 'g';
                const Hole hole{at[i], z, items[i].w, std::min(p(gar ? "garaje_alto" : "puerta_alto"), fh_ - 0.12), !gar && n("puerta_arco") ? Top::Arch : Top::Flat};
                if (gar) garage(wall, "portón" + tail + std::to_string(++ng), hole);
                else {
                    const std::string name = "puerta" + tail + std::to_string(++np);
                    door(wall, name, hole, mainFace);
                    if (base_ > 0.1 && !(mainFace && n("porche"))) stairs(wall, name + " · escalón", {at[i], 0, -base_}, dw + 0.7);
                }
                holes.push_back(hole);
            }
        }
    }
    return holes;
}

void Builder::stairs(Id parent, const std::string& name, const Vec3& at, double w) {
    const int k = std::max(1, int(std::ceil(base_ / 0.19 - 1e-9))) ;
    const double rise = base_ / k, run = base_ > 0.8 ? 0.26 : 0.32;
    for (int i = 0; i < k; ++i)                                         // el de más arriba, pegado al muro
        put(parent, name + " " + std::to_string(i + 1), {at.x, at.y - run * (i + 0.5), at.z}, box(w, run, base_ - rise * i), "zocalo", {}, i > 0);
}
void Builder::railing(Id parent, const std::string& name, const Vec3& at, double w, const Quat& rot) {
    Contours c{loopOf(Top::Flat, w, 0.95)};
    const int k = std::max(2, int(w / 0.16));
    for (int i = 0; i < k; ++i) {
        const double a = -w / 2 + 0.05 + (w - 0.1) * i / k + 0.02, e = -w / 2 + 0.05 + (w - 0.1) * (i + 1) / k - 0.02;
        c.push_back({{a, 0.08}, {e, 0.08}, {e, 0.87}, {a, 0.87}});
    }
    const Id r = put(parent, name, at, panel(std::move(c), 0.05), "baranda", rot);
    plain();
    put(r, name + " · pasamanos", {0, 0.025, 0.93}, box(w + 0.04, 0.1, 0.06), "baranda");
}

void Builder::facade(const Volume& v, const std::string& face, const Vec3& pos, double deg, double width, double full, bool gable, double shedL, double shedR, double skipA, double skipB, int windows, int doors, int garages) {
    const std::string name = v.tag.empty() ? face : face + " " + v.tag, level = v.first ? " (piso " + std::to_string(v.first + 1) + ")" : "";
    const Id wall = group(house_, "fachada " + name + level, pos, turn(deg));
    const double H = v.floors * fh_, rise = p("tejado_alto"), edge = 0.35;
    std::vector<Hole> holes;
    if (skipB > skipA) {
        holes = openings(wall, name, v, width, -width / 2 + edge, skipA - 0.1, windows / 2, doors, garages);
        const auto more = openings(wall, name + " 2", v, width, skipB + 0.1, width / 2 - edge, windows - windows / 2, 0, 0);
        holes.insert(holes.end(), more.begin(), more.end());
    } else holes = openings(wall, name, v, width, -width / 2 + edge, width / 2 - edge, windows, doors, garages);
    if (face == "frente" && v.tag.empty() && v.top && n("roseton")) {
        const double r = std::min(p("roseton_ancho"), width * 0.6);
        const Hole h{0, std::min(H - (gable ? r * 0.35 : r + 0.3), H + rise - r - 0.8), r, r, Top::Round};
        // Solo si cabe sin pisar otra ventana ni salirse de la pared.
        if (h.z > 0.1 && std::none_of(holes.begin(), holes.end(), [&](const Hole& o) { return std::fabs(o.x - h.x) < (o.w + h.w) / 2 + 0.1 && h.z < o.z + o.h + 0.1 && o.z < h.z + h.h + 0.1; })) {
            window(wall, "rosetón", h);
            holes.push_back(h);
        }
    }
    // Pared, con el hastial o la pendiente del tejado, y sus huecos.
    Loop shape{{-width / 2, 0}, {width / 2, 0}};
    if (gable) {
        const double side = H + rise * (full - width) / full;
        shape.push_back({width / 2, side}); shape.push_back({0, H + rise}); shape.push_back({-width / 2, side});
    } else { shape.push_back({width / 2, H + shedR}); shape.push_back({-width / 2, H + shedL}); }
    const bool split = v.first == 0 && n("planta_baja") == 1 && (v.floors > 1);
    const auto add = [&](const std::string& tag, const Loop& l, const char* part, double lo, double hi) {
        Contours c{l};
        for (const Hole& h : holes) if (h.z + h.h / 2 >= lo && h.z + h.h / 2 < hi) c.push_back(shift(loopOf(h.top, h.w, h.h), h.x, h.z));
        put(wall, "muro " + name + level + tag, {}, panel(std::move(c), kWall), part);
    };
    if (split) {
        add(" (planta baja)", cutLoop(shape, false, fh_, true), "planta_baja", -1, fh_);
        add("", cutLoop(shape, false, fh_, false), "muro", fh_, 1e9);
    } else add("", shape, v.first == 0 && n("planta_baja") == 1 ? "planta_baja" : "muro", -1, 1e9);
    // Franjas entre pisos y vigas vistas
    if (n("franja")) for (int f = 1; f <= v.floors; ++f) put(wall, "franja " + name + level + " " + std::to_string(f), {0, -0.03, f * fh_ - 0.16}, box(width + (deg == 0 || deg == 180 ? 0.12 : 0), 0.1, 0.3), "detalle");
    if (n("entramado")) {
        const double t = 0.16;
        const std::string beam = "viga " + name + level + " ";
        int k = 0;
        const auto clear = [&](double x, double z) { return std::none_of(holes.begin(), holes.end(), [&](const Hole& h) { return std::fabs(x - h.x) < h.w / 2 + 0.2 && z > h.z - fh_ * 0.9 && z < h.z + h.h; }); };
        for (int f = split || (v.first == 0 && n("planta_baja") == 1) ? 1 : 0; f < v.floors; ++f) {
            const double z = f * fh_;
            for (const double at : {z, z + fh_ - t}) { ++k; put(wall, beam + std::to_string(k), {0, -0.03, at}, box(width, 0.06, t), "vigas", {}, k > 1); }
            const int bays = std::max(2, int(width / 1.15 + 0.5));
            for (int i = 0; i <= bays; ++i) {
                const double x = std::clamp(-width / 2 + width * i / bays, -width / 2 + t / 2, width / 2 - t / 2);
                if (clear(x, z + 0.5)) put(wall, beam + std::to_string(++k), {x, -0.03, z}, box(t, 0.06, fh_), "vigas", {}, true);
                const double x1 = -width / 2 + width * (i + 1) / bays, mid = (x + x1) / 2;
                if (i < bays && (i == 0 || i == bays - 1) && clear(mid, z + 0.5) && clear(x1 - 0.1, z + 0.5) && clear(x + 0.1, z + 0.5)) {
                    const double dx = (i == 0 ? 1 : -1) * (x1 - x), dz = fh_ - 2 * t, l = std::sqrt(dx * dx + dz * dz);
                    put(wall, beam + std::to_string(++k), {mid - dx / 2, -0.028, z + t}, box(t * 0.8, 0.05, l), "vigas", Quat::euler(0, det::atan2(dx, dz), 0), true);
                }
            }
        }
        if (gable) for (const double sx : {-0.25, 0.0, 0.25}) put(wall, beam + std::to_string(++k), {sx * width, -0.03, H}, box(t, 0.06, rise * (1 - 2 * std::fabs(sx)) * 0.97), "vigas", {}, true);
    }
}

void Builder::roof(const Volume& v) {
    const int kind = n("tejado");
    const double z = v.z + v.floors * fh_, rise = p("tejado_alto"), eave = p("alero") + (n("porche") == 3 && v.tag.empty() ? p("porche_fondo") : 0), t = std::max(0.08, p("tejado_grueso"));
    const std::string tag = v.tag.empty() ? "" : " " + v.tag;
    if (kind == 0) {
        const double over = eave > 0.01 ? eave : 0.0, h = p("pretil");
        const Id r = put(house_, "tejado" + tag, {v.x, v.y, z}, box(v.w + 2 * over, v.d + 2 * over, t), "tejado");
        if (h > 0.02) {
            const double w = v.w + 2 * over, d = v.d + 2 * over;
            const auto side = [&](const std::string& name, const Vec3& at, double l, double deg) {
                Loop s{{-l / 2, 0}, {l / 2, 0}};
                if (n("almenas")) {                                     // perfil dentado
                    const int k = std::max(2, int(l / 1.1 + 0.5));
                    for (int i = k - 1; i >= 0; --i) {
                        const double a = -l / 2 + l * i / k, e = l / k;
                        s.push_back({a + e, h}); s.push_back({a + e * 0.75, h}); s.push_back({a + e * 0.75, h * 0.45}); s.push_back({a + e * 0.25, h * 0.45}); s.push_back({a + e * 0.25, h}); s.push_back({a, h});
                    }
                } else { s.push_back({l / 2, h}); s.push_back({-l / 2, h}); }
                Loop q;                                                 // sin puntos repetidos
                for (const Flat& f : s) if (q.empty() || q.back().x != f.x || q.back().z != f.z) q.push_back(f);
                put(r, name + tag, at, panel({q}, 0.18), n("almenas") ? "muro" : "detalle", turn(deg));
            };
            side("pretil frente", {0, -d / 2, t}, w, 0); side("pretil atrás", {0, d / 2, t}, w, 180);
            side("pretil derecha", {w / 2, 0, t}, d - 0.36, 90); side("pretil izquierda", {-w / 2, 0, t}, d - 0.36, -90);
        }
    } else if (kind == 2) {
        const double half = std::min(v.w, v.d) / 2, slope = rise / half, drop = eave * slope;
        const double wide = n("curvo") ? 2.9 : 2, down = n("curvo") ? 0.12 : 0;
        put(house_, "alero" + tag, {v.x, v.y, z - drop - down}, box(v.w + wide * eave, v.d + wide * eave, 0.1), "marco");
        put(house_, "tejado" + tag, {v.x, v.y, z - drop + 0.1}, {ShapeType::Hip, {v.w + 2 * eave, v.d + 2 * eave, rise + drop}, 4, {}}, "tejado");
        if (n("curvo")) put(house_, "tejado bajo" + tag, {v.x, v.y, z - drop - 0.02}, {ShapeType::Hip, {v.w + 2.9 * eave, v.d + 2.9 * eave, (rise + drop) * 0.55}, 4, {}}, "tejado");
    } else {
        // Uno o dos faldones: tablas inclinadas que apoyan en los muros.
        const bool shed = kind == 3, front = v.ridgeFront && !shed;
        const double span = front ? v.w : v.d, len = (front ? v.d : v.w) + 2 * p("vuelo"), run = shed ? span : span / 2, slope = rise / run, c = 1 / std::sqrt(1 + slope * slope);
        const Id r = group(house_, "tejado" + tag, {v.x, v.y, z}, turn(front ? 90 : 0));
        const auto board = [&](const std::string& name, double deg, double topGo) {
            const double horizontal = run + eave + topGo, l = horizontal / c, mid = -span / 2 - eave + horizontal / 2, zm = (mid + span / 2) * slope;
            const Quat q = turn(deg);
            put(r, name + tag, q.rotate({0, mid, zm}), box(len, l, t), "tejado", q * Quat::euler(det::atan2(slope, 1), 0, 0));
        };
        board("faldón frente", 0, shed ? eave : t * slope * c * 0.5);
        if (!shed) {
            board("faldón atrás", 180, t * slope * c * 0.5);
            const std::string pat = b_.pattern("tejado");
            if (pat == "teja") put(r, "cumbrera" + tag, {-len / 2, 0, rise + t}, {ShapeType::Capsule, {0.11, 0.11, len}, 12, {}}, "tejado", Quat::euler(0, rad(90), 0));
            else if (pat == "paja") put(r, "cumbrera" + tag, {-len / 2, 0, rise + t * 0.6}, {ShapeType::Capsule, {t * 0.9, t * 0.9, len}, 14, {}}, "tejado", Quat::euler(0, rad(90), 0));
        }
    }
    if (kind != 0) put(house_, "techo" + tag, {v.x, v.y, z - 0.1}, box(v.w - 2 * kWall, v.d - 2 * kWall, 0.08), "interior");
    if (v.tag.empty())
        for (int i = 0; i < n("chimeneas"); ++i) {
            const double x = v.w * (i ? -0.28 : 0.28);
            const Id c = put(house_, "chimenea " + std::to_string(i + 1), {v.x + x, v.y + v.d * 0.18, z}, box(0.7, 0.7, (kind ? rise : 0) + 0.9), "chimenea");
            put(c, "caperuza " + std::to_string(i + 1), {0, 0, (kind ? rise : 0) + 0.9}, box(0.9, 0.9, 0.14), "zocalo");
        }
}

void Builder::volume(const Volume& v) {
    const int kind = v.top ? n("tejado") : 0;
    const double rise = p("tejado_alto");
    const bool gx = kind == 1 && !v.ridgeFront, gf = kind == 1 && v.ridgeFront;
    const std::string tag = v.tag.empty() ? "" : " " + v.tag;
    for (int f = 0; f < v.floors; ++f)
        put(house_, "suelo" + tag + " " + std::to_string(v.first + f + 1), {v.x, v.y, v.z + f * fh_ - (f || v.first ? 0.12 : 0.02)}, box(v.w - (f || v.first ? 0.02 : 2 * kWall), v.d - (f || v.first ? 0.02 : 2 * kWall), f || v.first ? 0.14 : 0.04), "interior");
    const bool main = v.tag.empty();
    const double d2 = v.d - 2 * kWall, low = kind == 3 ? rise * kWall / v.d : 0;
    if (v.front) facade(v, "frente", {v.x, v.y - v.d / 2, v.z}, 0, v.w, v.w, gf, 0, 0, v.openFrom, v.openTo, n("ventanas_frente"), n("puertas_frente"), main ? n("garajes") : 0);
    if (v.back) facade(v, "atrás", {v.x, v.y + v.d / 2, v.z}, 180, v.w, v.w, gf, kind == 3 ? rise : 0, kind == 3 ? rise : 0, 0, 0, n("ventanas_atras"), main ? n("puertas_atras") : 0, 0);
    if (v.right) facade(v, "derecha", {v.x + v.w / 2, v.y, v.z}, 90, d2, v.d, gx, low, kind == 3 ? rise - low : 0, 0, 0, n("ventanas_lados"), 0, 0);
    if (v.left) facade(v, "izquierda", {v.x - v.w / 2, v.y, v.z}, -90, d2, v.d, gx, kind == 3 ? rise - low : 0, low, 0, 0, n("ventanas_lados"), 0, 0);
    if (v.top) roof(v);
}

// Planta redonda: paños rectos en círculo y tejado cónico.
void Builder::round() {
    const double r = w_ / 2, H = n("pisos") * fh_, eave = p("alero"), rise = p("tejado_alto");
    const int k = std::clamp(int(2 * kPi * r / 1.15), 14, 28);
    const double side = 2 * r * det::sin(kPi / k) / det::cos(kPi / k);
    const int windows = std::min(n("ventanas_frente") + n("ventanas_lados") * 2 + n("ventanas_atras"), k - 1), doors = std::max(0, std::min(n("puertas_frente"), 4));
    std::vector<char> what(size_t(k), 0);
    for (int i = 0; i < doors; ++i) what[size_t(k * i / std::max(1, doors))] = 'p';
    for (int i = 0, put1 = 0; i < k && put1 < windows; ++i) {            // repartidas entre los paños libres
        const size_t at = size_t((i * 2 + 2) % k + (i >= k / 2 ? 1 : 0)) % size_t(k);
        if (!what[at]) { what[at] = 'v'; ++put1; }
    }
    put(house_, "suelo 1", {0, 0, base_ - 0.02}, {ShapeType::Cylinder, {r - kWall, r - kWall, 0.04}, 32, {}}, "interior");
    int nv = 0, np = 0;
    Id first = 0;
    for (int i = 0; i < k; ++i) {
        const double deg = 360.0 * i / k;
        const Quat q = turn(deg);
        const std::string name = "paño " + std::to_string(i + 1);
        const Id wall = group(house_, name, q.rotate({0, -r, 0}) + Vec3{0, 0, base_}, q);
        Contours c{loopOf(Top::Flat, side, H)};
        if (what[size_t(i)] == 'p') {
            const Hole h{0, 0, std::min(p("puerta_ancho"), side - 0.12), std::min(p("puerta_alto"), H - 0.1), n("puerta_arco") ? Top::Arch : Top::Flat};
            const std::string d = "puerta " + std::to_string(++np);
            door(wall, d, h, true);
            if (base_ > 0.1) stairs(wall, d + " · escalón", {0, 0, -base_}, h.w + 0.5);
            c.push_back(loopOf(h.top, h.w, h.h));
        } else if (what[size_t(i)] == 'v') {
            const double hh = std::min(p("ventana_alto"), H - 0.3), z = std::clamp(p("ventana_altura"), 0.05, H - 0.15 - hh), ww = std::min(p("ventana_ancho"), side - 0.2);
            const Hole h{0, z, ww, n("ventana") == 2 ? ww : hh, n("ventana") == 1 ? Top::Arch : n("ventana") == 2 ? Top::Round : Top::Flat};
            window(wall, "ventana " + std::to_string(++nv), h);
            c.push_back(shift(loopOf(h.top, h.w, h.h), h.x, h.z));
        }
        const Id m = put(wall, "muro " + std::to_string(i + 1), {}, panel(std::move(c), kWall), "muro");
        if (!first) first = m;
        if (n("entramado")) put(wall, "poste " + std::to_string(i + 1), {-side / 2, 0, 0}, {ShapeType::Cylinder, {0.08, 0.07, H}, 10, {}}, "vigas");
    }
    const double z = base_ + H + 0.16;                                   // por encima de las esquinas de los paños
    if (n("tejado") == 0) { put(house_, "tejado", {0, 0, z}, {ShapeType::Cylinder, {r + eave, r + eave, 0.2}, 48, {}}, "tejado"); return; }
    const double drop = eave * rise / r, t = std::max(0.08, p("tejado_grueso"));
    put(house_, "alero", {0, 0, z - drop - t}, {ShapeType::Cylinder, {r + eave - 0.1, r + eave, t + 0.02}, 48, {}}, "tejado");
    put(house_, "tejado", {0, 0, z - drop}, {ShapeType::Cylinder, {r + eave, 0.05, rise + drop}, 48, {}}, "tejado");
    if (b_.pattern("tejado") == "paja") {
        put(house_, "remate", {0, 0, z + rise * 0.86}, {ShapeType::Cylinder, {r * 0.17, r * 0.05, rise * 0.24}, 20, {}}, "tejado");
        for (const double a : {40.0, 160.0, 280.0}) put(house_, "vara " + std::to_string(int(a)), {0, 0, z + rise * 0.98}, {ShapeType::Capsule, {0.035, 0.02, 0.8}, 8, {}}, "vigas", Quat::euler(0, 0, rad(a)) * Quat::euler(rad(22), 0, 0));
    }
}

void Builder::cross(Id parent, const Vec3& at, double s, const char* part) {
    const double a = s * 0.09, y = s * 0.62;
    put(parent, "cruz", at, panel({{{-a, 0}, {a, 0}, {a, y - a}, {s * 0.32, y - a}, {s * 0.32, y + a}, {a, y + a}, {a, s}, {-a, s}, {-a, y + a}, {-s * 0.32, y + a}, {-s * 0.32, y - a}, {-a, y - a}}}, s * 0.12), part);
}

void Builder::tower(double x, double y, const std::string& tag, bool entrance) {
    const double w = p("torre_ancho"), H = std::max(p("torre_alto"), 3.0), bell = std::min(2.6, H * 0.25), top = p("torre_remate");
    const Id g = group(house_, "torre" + tag, {x, y, 0});
    const double wide = w * 0.45, zb = H - bell - 0.45;
    put(g, "zócalo torre" + tag, {}, box(w + 0.16, w + 0.16, std::max(base_, 0.05)), "zocalo");
    put(g, "suelo campanario" + tag, {0, 0, zb - 0.2}, box(w - 2 * kWall, w - 2 * kWall, 0.15), "interior");
    for (int i = 0; i < 4; ++i) {
        const bool cut = i % 2;
        const double l = cut ? w - 2 * kWall : w;
        const Quat q = turn(i * 90);
        const std::string side = tag + " " + std::to_string(i + 1);
        const Id wall = group(g, "cara torre" + side, q.rotate({0, -w / 2, 0}) + Vec3{0, 0, base_}, q);
        Contours c{loopOf(Top::Flat, l, H - base_)};
        c.push_back(shift(loopOf(n("ventana") == 0 ? Top::Flat : Top::Arch, wide, bell), 0, zb - base_));
        put(wall, "marco campanario" + side, {0, -0.05, zb - base_}, panel({shift(loopOf(n("ventana") == 0 ? Top::Flat : Top::Arch, wide + 0.2, bell + 0.2), 0, -0.1), loopOf(n("ventana") == 0 ? Top::Flat : Top::Arch, wide, bell)}, 0.1), "marco");
        if (i == 0 && entrance) {
            const Hole h{0, 0, std::min(p("puerta_ancho"), w - 0.6), std::min(p("puerta_alto"), zb - base_ - 0.6), n("puerta_arco") ? Top::Arch : Top::Flat};
            door(wall, "puerta torre", h, true);
            if (base_ > 0.1) stairs(wall, "puerta torre · escalón", {0, 0, -base_}, h.w + 0.8);
            c.push_back(loopOf(h.top, h.w, h.h));
        } else if (i == 0 || !cut) {
            const double mid = (zb - base_) * 0.45;
            if (mid > 1.5 && p("ventana_alto") < mid) { const Hole h{0, mid, std::min(0.7, w * 0.3), std::min(1.4, mid * 0.6), n("ventana") == 0 ? Top::Flat : Top::Arch}; window(wall, "ventana torre" + side, h); c.push_back(shift(loopOf(h.top, h.w, h.h), h.x, h.z)); }
        }
        put(wall, "muro torre" + side, {}, panel(std::move(c), kWall), "muro");
    }
    if (n("campana")) {
        const Id b = group(g, "campana" + tag, {0, 0, zb + bell * 0.42});
        put(b, "campana bronce" + tag, {}, {ShapeType::Cylinder, {w * 0.17, w * 0.09, w * 0.24}, 24, {}}, "campana");
        put(b, "yugo" + tag, {0, 0, w * 0.24}, box(w - 0.3, 0.14, 0.14), "vigas");
    }
    put(g, "cornisa torre" + tag, {0, 0, H - 0.05}, box(w + 0.3, w + 0.3, 0.22), "detalle");
    if (top > 0.05) put(g, "aguja" + tag, {0, 0, H + 0.17}, {ShapeType::Hip, {w + 0.2, w + 0.2, top}, 4, {}}, "tejado");
    else for (int i = 0; i < 4; ++i) {
        const double l = i % 2 ? w + 0.3 - 0.36 : w + 0.3;
        put(g, "pretil torre" + tag + " " + std::to_string(i + 1), turn(i * 90).rotate({0, -(w + 0.3) / 2, 0}) + Vec3{0, 0, H + 0.17}, panel({loopOf(Top::Flat, l, 0.6)}, 0.18), "muro", turn(i * 90));
    }
    if (n("cruz")) cross(g, {0, -0.06, H + 0.12 + top}, 1.3, "hierro");
}

void Builder::porch(double w, double d) {
    const int kind = n("porche");
    const double f = p("porche_fondo"), H = std::min(fh_, p("porche_alto"));
    if (!kind || kind == 3) return;
    const int posts = std::max(2, n("columnas"));
    const double wide = std::clamp(p("porche_ancho"), 0.2, 1.0) * w, y = -d / 2 - f;
    const Id g = group(house_, "porche", {0, 0, base_});
    if (base_ > 0.05) {
        put(g, "suelo porche", {0, -d / 2 - f / 2, -base_}, box(wide, f, base_), "zocalo");
        stairs(g, "escalón porche", {0, y, -base_}, std::min(wide, std::max(2.2, p("puerta_ancho") + 1)));
    }
    if (kind == 1) {
        for (int i = 0; i < posts; ++i) put(g, "poste porche " + std::to_string(i + 1), {-wide / 2 + 0.12 + (wide - 0.24) * i / (posts - 1), y + 0.14, 0}, box(0.16, 0.16, H - 0.55), "vigas");
        put(g, "viga porche", {0, y + 0.14, H - 0.55}, box(wide, 0.18, 0.18), "vigas");
        const double a = det::atan2(0.42, f), l = std::sqrt(f * f + 0.42 * 0.42) + 0.35;
        put(g, "tejado porche", {0, -d / 2 - f / 2 - 0.16, H - 0.2 - 0.03}, box(wide + 0.5, l, std::max(0.08, p("tejado_grueso"))), "tejado", Quat::euler(a, 0, 0));
        return;
    }
    for (int i = 0; i < posts; ++i) {
        const Id c = put(g, "columna " + std::to_string(i + 1), {-wide / 2 + 0.35 + (wide - 0.7) * i / (posts - 1), y + 0.35, 0}, {ShapeType::Cylinder, {0.24, 0.2, H - 0.25}, 24, {}}, "columnas");
        put(c, "basa " + std::to_string(i + 1), {}, box(0.62, 0.62, 0.14), "columnas");
        put(c, "capitel " + std::to_string(i + 1), {0, 0, H - 0.25}, box(0.6, 0.6, 0.25), "columnas");
    }
    put(g, "entablamento", {0, -d / 2 - f / 2, H}, box(wide, f, 0.5), "columnas");
    put(g, "cornisa", {0, -d / 2 - f / 2 - 0.06, H + 0.5}, box(wide + 0.24, f + 0.12, 0.12), "columnas");
    put(g, "frontón", {0, -d / 2 - f / 2 - 0.03, H + 0.62}, {ShapeType::Prism, {f + 0.06, wide + 0.2, wide * 0.17}, 4, {}}, "columnas", turn(90));
}

void Builder::signs(double w, double d, double top) {
    // Sobre la pared o, si cae dentro del pórtico, sobre su frente.
    const auto front = [&](double x, double z) {
        const double pw = std::clamp(p("porche_ancho"), 0.2, 1.0) * w, ph = std::min(fh_, p("porche_alto"));
        const bool on = n("planta") == 0 && n("porche") == 2 && std::fabs(x) < pw / 2 && z > ph - 0.3 && z < ph + 0.7 + pw * 0.17;
        return -d / 2 - (on ? p("porche_fondo") + 0.03 : 0) - (n("franja") && !on ? 0.14 : 0.06);
    };
    const double size = p("rotulo_alto"), x0 = p("rotulo_lado") * (w / 2), z = base_ + p("rotulo_altura") * top, y = front(x0, z - base_);
    const std::u32string text = decode(b_.sign);
    if (!text.empty()) {
        // Las letras se encogen si no caben en la fachada.
        const double units = double(text.size()) * 6 - 2, room = w * 0.92, k = std::min(size / 6, room / units), bar = k * 0.95;
        const Id g = group(house_, "rótulo", {x0, y, z});
        double x = -units * k / 2;
        int c = 0;
        for (char32_t ch : text) {
            char32_t accent = 0;
            for (const auto& [from, to] : {std::pair{U'Á', U'A'}, std::pair{U'É', U'E'}, std::pair{U'Í', U'I'}, std::pair{U'Ó', U'O'}, std::pair{U'Ú', U'U'}, std::pair{U'Ü', U'U'}, std::pair{U'Ñ', U'N'}, std::pair{U'À', U'A'}, std::pair{U'È', U'E'}, std::pair{U'Ù', U'U'}})
                if (ch == from) { accent = ch == U'Ñ' || ch == U'Ü' ? U'~' : U'\''; ch = to; break; }
            const auto it = letters().find(ch);
            const char* q = it == letters().end() ? "0006 0646 4640 4000" : it->second;     // lo que no conoce, un recuadro
            ++c;
            int s = 0;
            const auto stroke = [&](Flat a, Flat e) {
                const double dx = (e.x - a.x) * k, dz = (e.z - a.z) * k, l = std::sqrt(dx * dx + dz * dz), ang = det::atan2(dx, dz);
                const auto [sn, cs] = det::sincos(ang);
                put(g, "letra " + std::to_string(c) + "." + std::to_string(++s), {x + a.x * k - sn * bar / 2, -0.02, a.z * k - cs * bar / 2}, box(bar, 0.08, l + bar), "rotulo", Quat::euler(0, ang, 0), true);
                plain();
            };
            for (; *q; q += q[4] ? 5 : 4) stroke({double(q[0] - '0'), double(q[1] - '0')}, {double(q[2] - '0'), double(q[3] - '0')});
            if (accent == U'~') stroke({1, 7.6}, {3, 7.6});
            else if (accent) stroke({1.7, 7.3}, {2.6, 8.3});
            x += 6 * k;
        }
    }
    const int e = n("emblema");
    if (!e) return;
    const double s = p("emblema_ancho") / 2;
    Loop l;
    if (e == 1) { const double a = s * 0.34; l = {{-a, -s}, {a, -s}, {a, -a}, {s, -a}, {s, a}, {a, a}, {a, s}, {-a, s}, {-a, a}, {-s, a}, {-s, -a}, {-a, -a}}; }
    if (e == 2) for (int i = 0; i < 10; ++i) { const auto [sn, cs] = det::sincos(kPi / 2 + 2 * kPi * i / 10); const double r = i % 2 ? s * 0.42 : s; l.push_back({r * cs, r * sn}); }
    if (e == 3) l = {{0, -s}, {s * 0.55, -s * 0.55}, {s * 0.85, 0}, {s * 0.85, s * 0.8}, {0, s}, {-s * 0.85, s * 0.8}, {-s * 0.85, 0}, {-s * 0.55, -s * 0.55}};
    if (e == 4) for (int i = 0; i < 32; ++i) { const auto [sn, cs] = det::sincos(2 * kPi * i / 32); l.push_back({s * cs, s * sn}); }
    const Id g = group(house_, "emblema", {p("emblema_lado") * (w / 2), front(p("emblema_lado") * (w / 2), p("emblema_altura") * top), base_ + p("emblema_altura") * top});
    put(g, "emblema fondo", {0, -0.01, 0}, panel({l}, 0.08), "emblema");
}

// Tela con pliegues de verdad: una tira ondulada, vista desde arriba, que cuelga de la barra.
void Builder::curtain(Id wall, const std::string& name, const Hole& h) {
    const Id g = group(wall, name, {h.x, 0, h.z});
    const double over = 0.22, top = std::min(h.h + 0.16, fh_ - h.z - 0.04);
    if (n("cortinas") == 3) {
        const int k = std::max(3, int(h.h / 0.075));
        for (int i = 0; i < k; ++i) put(g, name + " · lama " + std::to_string(i + 1), {0, 0.045, h.h * (i + 0.5) / k}, box(h.w - 0.03, 0.05, 0.006), "cortina", Quat::euler(rad(28), 0, 0)), plain();
        put(g, name + " · cajón", {0, 0.045, h.h - 0.06}, box(h.w - 0.02, 0.07, 0.06), "cortina");
        return;
    }
    const double drop = h.z > 0.5 ? std::min(h.h + 0.45, h.z + top - 0.03) : h.z + top - 0.03, half = h.w / 2 + over;
    put(g, name + " · barra", {-half - 0.08, -0.155, top}, {ShapeType::Cylinder, {0.013, 0.013, 2 * half + 0.16}, 12, {}}, "hierro", Quat::euler(0, rad(90), 0));
    for (const double s : {-1.0, 1.0}) put(g, name + (s < 0 ? " · remate izq" : " · remate der"), {s * (half + 0.09), -0.155, top}, {ShapeType::Sphere, {0.028, 0.028, 0.028}, 12, {}}, "hierro");
    const double w = n("cortinas") == 2 ? half + 0.01 : half * 0.42;
    for (const double s : {-1.0, 1.0}) {
        const int folds = std::max(3, int(w / 0.085)), steps = folds * 8;
        Loop front, back;
        for (int i = 0; i <= steps; ++i) {
            const double t = double(i) / steps, y = 0.026 * det::sin(2 * kPi * t * folds);
            front.push_back({s * (half - w * t), y - 0.005});
            back.push_back({s * (half - w * t), y + 0.005});
        }
        front.insert(front.end(), back.rbegin(), back.rend());
        put(g, name + (s < 0 ? " · tela izq" : " · tela der"), {0, -0.155, top - 0.015}, panel({front}, drop), "cortina", Quat::euler(rad(-90), 0, 0));
    }
}
std::vector<Node> Builder::room() {
    room_ = true;
    base_ = 0;
    fh_ = p("alto"); w_ = p("ancho"); d_ = p("fondo");
    const bool airy = n("luz") == 0;
    house_ = group(0, "habitación", {});
    // El ratón ignora suelo, paredes y techo: se arrastra la cámara. Puertas y ventanas sí se eligen.
    const auto fixed = [&] { out_.back().locked = true; };
    put(house_, "suelo", {0, 0, -0.1}, box(w_ + 2 * kWall, d_ + 2 * kWall, 0.1), "suelo"); fixed();
    const auto side = [&](const std::string& face, const Vec3& at, double deg, double width, double extra, int windows, int doors) {
        const Id g = group(house_, "pared " + face, at, turn(deg));
        out_.back().cut = Node::Cut::FromBack;
        const std::vector<Hole> holes = openings(g, face, Volume{"", 0, 0, width, width, 0, 0, 1}, width, -width / 2 + 0.2, width / 2 - 0.2, windows, doors, 0);
        Contours c{{{-width / 2 - extra, 0}, {width / 2 + extra, 0}, {width / 2 + extra, fh_}, {-width / 2 - extra, fh_}}};
        for (const Hole& h : holes) c.push_back(shift(loopOf(h.top, h.w, h.h), h.x, h.z));
        put(g, "muro " + face, {}, panel(std::move(c), kWall), face == "fondo" ? "pared_fondo" : "pared"); fixed();
        // Tiras al pie de la pared, cortadas donde hay un hueco.
        const auto strip = [&](const std::string& name, double high, double thick, const char* part) {
            std::vector<Hole> low;
            for (const Hole& h : holes) if (h.z < high) low.push_back(h);
            std::sort(low.begin(), low.end(), [](const Hole& a, const Hole& b) { return a.x < b.x; });
            double x = -width / 2;
            for (size_t i = 0; i <= low.size(); ++i) {
                const double to = i < low.size() ? low[i].x - low[i].w / 2 - 0.10 : width / 2;
                if (to - x > 0.02) { put(g, name + " " + face + " " + std::to_string(i + 1), {(x + to) / 2, -thick / 2, 0}, box(to - x, thick, high), part); fixed(); }
                if (i < low.size()) x = low[i].x + low[i].w / 2 + 0.10;
            }
        };
        const double panelHigh = std::min(p("friso"), fh_);
        if (panelHigh > 0.05) {
            strip("friso", panelHigh, 0.02, "friso");
            if (panelHigh < fh_ - 0.1 && std::none_of(holes.begin(), holes.end(), [&](const Hole& h) { return h.z < panelHigh + 0.05 && h.z + h.h > panelHigh; })) { put(g, "remate del friso " + face, {0, -0.02, panelHigh}, box(width, 0.04, 0.04), "marco"); fixed(); }
        }
        if (n("rodapie")) strip("rodapié", 0.10, 0.028, "marco");
        if (n("moldura")) { put(g, "moldura " + face, {0, -0.04, fh_ - 0.09}, box(width, 0.08, 0.09), "marco"); fixed(); }
    };
    const int walls = n("paredes");
    side("fondo", {0, d_ / 2, 0}, 0, w_, kWall, n("ventanas_fondo"), n("puertas_fondo"));
    side("izquierda", {-w_ / 2, 0, 0}, 90, d_, 0, n("ventanas_izquierda"), n("puertas_izquierda"));
    if (walls < 2) side("derecha", {w_ / 2, 0, 0}, -90, d_, 0, n("ventanas_derecha"), n("puertas_derecha"));
    if (walls < 1) side("frente", {0, -d_ / 2, 0}, 180, w_, kWall, n("ventanas_frente"), n("puertas_frente"));
    if (n("techo")) {
        const Id t = group(house_, "techo", {0, 0, fh_});
        out_.back().cut = Node::Cut::FromAbove;
        put(t, "cielo raso", {}, box(w_ + 2 * kWall, d_ + 2 * kWall, 0.1), "techo"); fixed();
        for (int i = 0, k = n("vigas"); i < k; ++i) { put(t, "viga " + std::to_string(i + 1), {-w_ / 2 + w_ * (i + 0.5) / k, 0, -0.18}, box(0.15, d_, 0.18), "vigas"); fixed(); }
    }
    for (Node& k : out_) k.airy = airy;
    return std::move(out_);
}
std::vector<Node> Builder::run() {
    fh_ = p("alto_piso");
    w_ = p("ancho"); d_ = p("fondo");
    const double lift = p("pilotes");
    base_ = p("zocalo");
    const int floors = std::max(1, n("pisos"));
    house_ = group(0, "casa", {0, 0, lift});
    const bool roundPlan = n("planta") == 1, around = n("porche") == 3 && !roundPlan;
    const double cf = around ? p("porche_fondo") : 0;
    if (lift > 0.05) {                                                  // palafito: postes, plataforma y escalera
        const int a = std::max(2, int(w_ / 2.4 + 0.5) + 1), b = std::max(2, int(d_ / 2.4 + 0.5) + 1);
        for (int i = 0; i < a; ++i) for (int j = 0; j < b; ++j)
            put(house_, "pilote " + std::to_string(i * b + j + 1), {(w_ - 0.5) * (double(i) / (a - 1) - 0.5), (d_ - 0.5) * (double(j) / (b - 1) - 0.5), -lift - 0.6}, {ShapeType::Cylinder, {0.11, 0.09, lift + 0.6}, 10, {}}, "vigas");
        const int k = std::max(2, int(lift / 0.24));
        for (int i = 0; i < k; ++i) put(house_, "peldaño " + std::to_string(i + 1), {0, -d_ / 2 - p("porche_fondo") * (n("porche") == 1) - 0.25 * (i + 0.7), -lift * (i + 0.5) / k}, box(1.1, 0.28, 0.06), "vigas");
    }
    if (base_ > 0.02) {
        if (roundPlan) put(house_, "zócalo", {}, {ShapeType::Cylinder, {w_ / 2 + 0.12, w_ / 2 + 0.1, base_}, 32, {}}, "zocalo");
        else if (around) {
            const int k = std::max(1, int(base_ / 0.22 + 0.5));
            for (int i = 0; i < k; ++i) { const double g = cf + 0.35 + 0.32 * (k - 1 - i); put(house_, "grada " + std::to_string(i + 1), {0, 0, base_ * i / k}, box(w_ + 2 * g, d_ + 2 * g, base_ / k), "zocalo"); }
        } else put(house_, "zócalo", {}, box(w_ + 0.12, d_ + 0.12, base_), "zocalo");
    }
    if (roundPlan) { round(); signs(w_, d_, floors * fh_); return std::move(out_); }
    const int wings = n("alas"), tower1 = n("torre");
    const double aw = std::min(p("ala_ancho"), w_ * 0.45), ad = p("ala_fondo"), back = p("retranqueo"), tw = p("torre_ancho");
    const bool ridge = n("hastial") == 1;
    const bool tiers = std::fabs(back) > 0.01 || n("tejadillos");
    double top = floors * fh_;
    for (int f = 0; f < floors; f += tiers ? 1 : floors) {
        Volume v;
        const double s = back * f;
        v.x = 0; v.y = 0; v.w = std::max(1.6, w_ - 2 * s); v.d = std::max(1.6, d_ - 2 * s); v.z = base_ + f * fh_;
        v.first = f; v.floors = tiers ? 1 : floors; v.ridgeFront = ridge || around;
        v.top = f + v.floors >= floors;
        if (tower1 == 1) { v.openFrom = -tw / 2; v.openTo = tw / 2; v.doors = false; }
        if (wings && ad > 0.1) {
            if (wings == 3) { v.openFrom = v.openTo = 0; }
        }
        volume(v);
        if (n("tejadillos") && !v.top) {
            const double e = p("alero"), half = std::min(v.w, v.d) / 2 + e, h = std::min(half * 0.42, fh_ * 0.85), drop = e * h / half;
            put(house_, "alero piso " + std::to_string(f + 1), {0, 0, v.z + fh_ - drop - 0.08}, box(v.w + 2 * e, v.d + 2 * e, 0.09), "marco");
            put(house_, "tejadillo piso " + std::to_string(f + 1), {0, 0, v.z + fh_ - drop}, {ShapeType::Hip, {v.w + 2 * e, v.d + 2 * e, h}, 4, {}}, "tejado");
        }
    }
    if (wings && ad > 0.1)
        for (const int side : {-1, 1}) {
            if (!(wings & (side < 0 ? 1 : 2))) continue;
            Volume v;
            v.tag = side < 0 ? "ala izquierda" : "ala derecha";
            v.x = side * (w_ / 2 + aw / 2 - 0.02); v.w = aw; v.d = d_ + ad; v.y = -ad / 2; v.z = base_;
            v.first = 0; v.floors = std::max(1, std::min(n("ala_pisos"), 12)); v.ridgeFront = true; v.doors = false;
            if (base_ > 0.02) put(house_, "zócalo " + v.tag, {v.x, v.y, 0}, box(v.w + 0.12, v.d + 0.12, base_), "zocalo");
            volume(v);
        }
    if (around) {
        const int a = std::max(2, n("columnas")), b = std::max(2, int((d_ + 2 * cf) / ((w_ + 2 * cf) / (a - 1)) + 0.5) + 1);
        const double W = w_ + 2 * cf - 0.6, D = d_ + 2 * cf - 0.6, r = std::clamp(top * 0.055, 0.16, 0.55);
        const double rise = p("tejado_alto"), slope = n("tejado") == 0 ? 0 : rise / ((n("tejado") == 1 ? w_ : std::min(w_, d_)) / 2), low = std::max(top - cf * slope, 1.6), tall = low - 0.55;
        int k = 0;
        const auto column = [&](double x, double y) {
            const std::string i = std::to_string(++k);
            const Id c = put(house_, "columna " + i, {x, y, base_}, {ShapeType::Cylinder, {r, r * 0.82, tall - r * 0.9}, 24, {}}, "columnas");
            put(c, "basa " + i, {}, {ShapeType::Cylinder, {r * 1.25, r * 1.2, r * 0.45}, 24, {}}, "columnas");
            put(c, "capitel " + i, {0, 0, tall - r * 0.9}, box(r * 2.5, r * 2.5, r * 0.9), "columnas");
        };
        for (int i = 0; i < a; ++i) for (const double y : {-0.5, 0.5}) column(W * (double(i) / (a - 1) - 0.5), D * y);
        for (int j = 1; j + 1 < b; ++j) for (const double x : {-0.5, 0.5}) column(W * x, D * (double(j) / (b - 1) - 0.5));
        // El tejado cubre la columnata: entablamento y frontones, a su misma pendiente.
        const double ew = w_ + 2 * cf, ed = d_ + 2 * cf;
        if (n("tejado") == 1) {
            const double z = base_ + low - 0.02, hh = (ew / 2) * slope;
            for (const double s : {-1.0, 1.0}) put(house_, s < 0 ? "frontón frente" : "frontón atrás", {0, s * (ed / 2 - 0.15) - 0.15, z}, panel({{{-ew / 2, 0}, {ew / 2, 0}, {0, hh}}}, 0.3), "columnas");
        }
        for (const double s : {-1.0, 1.0}) {
            put(house_, s < 0 ? "arquitrabe frente" : "arquitrabe atrás", {0, s * (ed / 2 - 0.3), base_ + low - 0.55}, box(ew, 0.6, 0.55), "columnas");
            put(house_, s < 0 ? "arquitrabe izquierda" : "arquitrabe derecha", {s * (ew / 2 - 0.3), 0, base_ + low - 0.55}, box(0.6, ed - 1.2, 0.55), "columnas");
        }
    }
    porch(w_, d_);
    if (n("balcon") == 2 && floors > 1)                                 // corredor con baranda en los pisos altos
        for (int f = 1; f < floors; ++f) {
            const std::string i = std::to_string(f + 1);
            const double bd = 1.1;
            const Id b = put(house_, "balcón corrido piso " + i, {0, -d_ / 2 - bd / 2, base_ + f * fh_ - 0.12}, box(w_, bd, 0.14), "vigas");
            railing(b, "baranda piso " + i, {0, -bd / 2 + 0.02, 0.14}, w_);
            railing(b, "baranda izq piso " + i, {-w_ / 2 + 0.02, 0.02, 0.14}, bd - 0.08, turn(-90));
            railing(b, "baranda der piso " + i, {w_ / 2 - 0.02, 0.02, 0.14}, bd - 0.08, turn(90));
            const int posts = std::max(2, n("columnas"));
            for (int k = 0; k < posts; ++k) {
                const double x = -w_ / 2 + 0.08 + (w_ - 0.16) * k / (posts - 1);
                put(b, "pie derecho " + i + "." + std::to_string(k + 1), {x, -bd / 2 + 0.07, 0.14}, box(0.13, 0.13, std::max(1.0, fh_ - 0.14 - (n("tejado") == 1 || n("tejado") == 2 ? std::min(bd, p("alero")) * p("tejado_alto") / (d_ / 2) * 0.8 : 0))), "vigas");
                put(b, "ménsula " + i + "." + std::to_string(k + 1), {x, 0.1, -0.16}, box(0.12, bd - 0.2, 0.16), "vigas");
            }
        }
    if (tower1 == 1) tower(0, -d_ / 2 - tw / 2 + 0.25, "", true);
    if (tower1 == 2 || tower1 == 3) tower(-w_ / 2 - tw / 2 + 0.3, -d_ / 2 + tw / 2 - 0.5, tower1 == 3 ? " izquierda" : "", false);
    if (tower1 == 3) tower(w_ / 2 + tw / 2 - 0.3, -d_ / 2 + tw / 2 - 0.5, " derecha", false);
    if (tower1 == 0 && n("cruz")) cross(house_, {0, ridge ? -d_ / 2 + 0.1 : 0, base_ + top + (n("tejado") ? p("tejado_alto") : 0) + 0.08}, 1.2, "hierro");
    signs(w_, d_, top);
    if (n("mastil")) {
        const Id m = put(house_, "mástil", {-w_ / 2 - 0.6 - (wings & 1 ? aw : 0), -d_ / 2 - 2.2 - (wings ? ad : 0), 0}, {ShapeType::Cylinder, {0.06, 0.04, 6.5}, 12, {}}, "hierro");
        put(m, "bandera", {0.68, 0.02, 5.4}, panel({{{-0.65, 0.04}, {-0.2, -0.05}, {0.25, 0.04}, {0.65, -0.03}, {0.65, 0.85}, {0.25, 0.93}, {-0.2, 0.84}, {-0.65, 0.93}}}, 0.015), "bandera");
    }
    return std::move(out_);
}
}  // namespace

const std::vector<BuildingParam>& buildingParams(const char* kind) {
    static const std::vector<BuildingParam> none;
    if (std::string(kind) == "terreno") return none;
    if (std::string(kind) == "habitacion") return roomParams();
    if (*kind) return natureParams(kind);
    static const std::vector<BuildingParam> t = {
        {"planta", "Planta", "Medidas", 0, 1, 0, 1, 0, {"Rectangular", "Redonda"}},
        {"ancho", "Ancho (m)", "Medidas", 2, 60, 8, 0.1, 1, {}}, {"fondo", "Fondo (m)", "Medidas", 2, 60, 6, 0.1, 1, {}},
        {"pisos", "Pisos", "Medidas", 1, 20, 1, 1, 0, {}}, {"alto_piso", "Alto de piso (m)", "Medidas", 1.2, 14, 2.8, 0.05, 2, {}},
        {"zocalo", "Zócalo (m)", "Medidas", 0, 3, 0.25, 0.05, 2, {}}, {"pilotes", "Altura sobre pilotes (m)", "Medidas", 0, 6, 0, 0.1, 1, {}},
        {"retranqueo", "Cada piso se mete (m)", "Medidas", -1, 3, 0, 0.05, 2, {}},
        {"tejado", "Tipo", "Tejado", 0, 3, 1, 1, 0, {"Plano", "Dos aguas", "Cuatro aguas", "Un agua"}},
        {"tejado_alto", "Alto (m)", "Tejado", 0.1, 20, 1.8, 0.05, 2, {}}, {"alero", "Alero (m)", "Tejado", 0, 4, 0.45, 0.05, 2, {}}, {"vuelo", "Vuelo a los lados (m)", "Tejado", 0, 3, 0.35, 0.05, 2, {}},
        {"tejado_grueso", "Grosor (m)", "Tejado", 0.05, 1, 0.12, 0.01, 2, {}}, {"hastial", "Triángulo del tejado", "Tejado", 0, 1, 0, 1, 0, {"A los lados", "En el frente"}},
        {"curvo", "Aleros abiertos", "Tejado", 0, 1, 0, 1, 0, {"No", "Sí"}}, {"tejadillos", "Tejadillo en cada piso", "Tejado", 0, 1, 0, 1, 0, {"No", "Sí"}},
        {"pretil", "Pretil del tejado plano (m)", "Tejado", 0, 2, 0.4, 0.05, 2, {}}, {"almenas", "Almenas", "Tejado", 0, 1, 0, 1, 0, {"No", "Sí"}}, {"chimeneas", "Chimeneas", "Tejado", 0, 2, 0, 1, 0, {}},
        {"puerta", "Puerta principal", "Puertas", 0, 3, 0, 1, 0, {"De una hoja", "De dos hojas", "De cristal", "Hueco sin puerta"}}, {"puerta_arco", "En arco", "Puertas", 0, 1, 0, 1, 0, {"No", "Sí"}}, {"cuarterones", "Con cuarterones", "Puertas", 0, 1, 1, 1, 0, {"No", "Sí"}},
        {"puertas_frente", "En el frente", "Puertas", 0, 8, 1, 1, 0, {}}, {"puertas_atras", "Detrás", "Puertas", 0, 4, 0, 1, 0, {}},
        {"puerta_ancho", "Ancho (m)", "Puertas", 0.5, 5, 0.95, 0.05, 2, {}}, {"puerta_alto", "Alto (m)", "Puertas", 1, 8, 2.1, 0.05, 2, {}}, {"puertas_abiertas", "Abrir todas", "Puertas", 0, 1, 0, 0.05, 2, {}},
        {"garajes", "Portones", "Puertas", 0, 6, 0, 1, 0, {}}, {"garaje_ancho", "Ancho del portón (m)", "Puertas", 1.5, 8, 3.4, 0.1, 1, {}}, {"garaje_alto", "Alto del portón (m)", "Puertas", 1.5, 8, 3.4, 0.1, 1, {}}, {"garajes_abiertos", "Abrir portones", "Puertas", 0, 1, 0, 0.05, 2, {}},
        {"ventana", "Forma", "Ventanas", 0, 2, 0, 1, 0, {"Recta", "En arco", "Redonda"}},
        {"ventanas_frente", "En el frente, por piso", "Ventanas", 0, 16, 2, 1, 0, {}}, {"ventanas_atras", "Detrás, por piso", "Ventanas", 0, 16, 2, 1, 0, {}}, {"ventanas_lados", "A cada lado, por piso", "Ventanas", 0, 16, 1, 1, 0, {}},
        {"ventana_ancho", "Ancho (m)", "Ventanas", 0.25, 8, 1.1, 0.05, 2, {}}, {"ventana_alto", "Alto (m)", "Ventanas", 0.25, 8, 1.2, 0.05, 2, {}}, {"ventana_altura", "Altura desde el suelo (m)", "Ventanas", 0.05, 8, 0.95, 0.05, 2, {}},
        {"cruceta", "Divisiones", "Ventanas", 0, 2, 1, 1, 0, {"Ninguna", "Cruz", "Cuadrícula"}}, {"alfeizar", "Alféizar", "Ventanas", 0, 1, 1, 1, 0, {"No", "Sí"}}, {"contraventanas", "Contraventanas", "Ventanas", 0, 1, 0, 1, 0, {"No", "Sí"}}, {"rejas", "Rejas", "Ventanas", 0, 1, 0, 1, 0, {"No", "Sí"}},
        {"ventanas_abiertas", "Abrir todas", "Ventanas", 0, 1, 0, 0.05, 2, {}},
        {"porche", "Entrada cubierta", "Porche y balcones", 0, 3, 0, 1, 0, {"Ninguna", "Porche con postes", "Pórtico con frontón", "Columnas alrededor"}}, {"porche_fondo", "Fondo (m)", "Porche y balcones", 0.6, 8, 1.8, 0.1, 1, {}},
        {"porche_ancho", "Ancho respecto a la casa", "Porche y balcones", 0.2, 1, 1, 0.05, 2, {}}, {"porche_alto", "Alto (m)", "Porche y balcones", 2, 14, 2.8, 0.05, 2, {}}, {"columnas", "Postes o columnas", "Porche y balcones", 2, 16, 4, 1, 0, {}},
        {"balcon", "Balcones", "Porche y balcones", 0, 2, 0, 1, 0, {"Ninguno", "Uno por ventana", "Corrido"}},
        {"alas", "Alas laterales", "Alas y torres", 0, 3, 0, 1, 0, {"Ninguna", "Izquierda", "Derecha", "Las dos"}}, {"ala_ancho", "Ancho del ala (m)", "Alas y torres", 2, 30, 4, 0.1, 1, {}}, {"ala_fondo", "Cuánto sobresale (m)", "Alas y torres", 0.2, 30, 3, 0.1, 1, {}}, {"ala_pisos", "Pisos del ala", "Alas y torres", 1, 12, 1, 1, 0, {}},
        {"torre", "Torre", "Alas y torres", 0, 3, 0, 1, 0, {"Ninguna", "En el centro", "A un lado", "A los dos lados"}}, {"torre_ancho", "Ancho de la torre (m)", "Alas y torres", 1.5, 12, 3, 0.1, 1, {}}, {"torre_alto", "Alto de la torre (m)", "Alas y torres", 3, 60, 12, 0.1, 1, {}}, {"torre_remate", "Alto de la aguja (m)", "Alas y torres", 0, 30, 3, 0.1, 1, {}},
        {"campana", "Campana", "Alas y torres", 0, 1, 0, 1, 0, {"No", "Sí"}},
        {"planta_baja", "Planta baja distinta", "Detalles", 0, 1, 0, 1, 0, {"No", "Sí"}}, {"entramado", "Vigas a la vista", "Detalles", 0, 1, 0, 1, 0, {"No", "Sí"}}, {"franja", "Franja entre pisos", "Detalles", 0, 1, 0, 1, 0, {"No", "Sí"}},
        {"corte", "Quitar la pared de delante", "Ver por dentro", 0, 1, 0, 1, 0, {"No", "Sí, la que dé a la cámara"}},
        {"cruz", "Cruz en lo alto", "Detalles", 0, 1, 0, 1, 0, {"No", "Sí"}}, {"roseton", "Rosetón", "Detalles", 0, 1, 0, 1, 0, {"No", "Sí"}}, {"roseton_ancho", "Ancho del rosetón (m)", "Detalles", 0.5, 8, 1.8, 0.1, 1, {}}, {"mastil", "Mástil con bandera", "Detalles", 0, 1, 0, 1, 0, {"No", "Sí"}},
        {"rotulo_alto", "Alto de las letras (m)", "Rótulo y emblema", 0.1, 3, 0.5, 0.05, 2, {}}, {"rotulo_altura", "Altura del rótulo", "Rótulo y emblema", 0, 1.3, 0.85, 0.01, 2, {}}, {"rotulo_lado", "Rótulo a un lado", "Rótulo y emblema", -1, 1, 0, 0.02, 2, {}},
        {"emblema", "Emblema", "Rótulo y emblema", 0, 4, 0, 1, 0, {"Ninguno", "Cruz", "Estrella", "Escudo", "Círculo"}}, {"emblema_ancho", "Ancho del emblema (m)", "Rótulo y emblema", 0.2, 5, 1, 0.05, 2, {}}, {"emblema_altura", "Altura del emblema", "Rótulo y emblema", 0, 1.3, 0.7, 0.01, 2, {}}, {"emblema_lado", "Emblema a un lado", "Rótulo y emblema", -1, 1, 0, 0.02, 2, {}},
    };
    return t;
}
const std::vector<BuildingPart>& buildingParts(const char* kind) {
    static const std::vector<BuildingPart> none;
    if (std::string(kind) == "terreno") return none;
    if (std::string(kind) == "habitacion") return roomParts();
    if (*kind) return natureParts(kind);
    static const std::vector<BuildingPart> t = {
        {"muro", "Muros", {232, 222, 200}, "yeso"}, {"planta_baja", "Muros de la planta baja", {168, 158, 142}, "piedra"}, {"tejado", "Tejado", {166, 78, 52}, "teja"}, {"zocalo", "Zócalo y escalones", {165, 156, 140}, "piedra"},
        {"marco", "Marcos", {245, 242, 232}, ""}, {"puerta", "Puertas", {120, 74, 44}, "madera"}, {"porton", "Portones", {178, 44, 38}, ""}, {"cristal", "Cristales", {104, 142, 164}, "vidrio"}, {"contraventana", "Contraventanas", {70, 110, 86}, "madera"},
        {"vigas", "Vigas y postes", {92, 62, 40}, "madera"}, {"columnas", "Columnas", {236, 230, 214}, "yeso"}, {"baranda", "Barandas", {92, 62, 40}, ""}, {"hierro", "Hierro", {52, 50, 52}, ""}, {"detalle", "Franjas y cornisas", {214, 204, 184}, ""},
        {"chimenea", "Chimeneas", {154, 106, 82}, "ladrillo"}, {"campana", "Campana", {176, 132, 58}, ""}, {"rotulo", "Letras del rótulo", {40, 44, 60}, ""}, {"emblema", "Emblema", {40, 120, 90}, ""}, {"bandera", "Bandera", {210, 60, 50}, ""}, {"interior", "Interior", {150, 138, 122}, ""}};
    return t;
}
namespace {
const BuildingParam* paramOf(const std::string& kind, const std::string& k) { for (const BuildingParam& p : buildingParams(kind.c_str())) if (k == p.key) return &p; return nullptr; }
const BuildingPart* partOf(const std::string& kind, const std::string& k) { for (const BuildingPart& p : buildingParts(kind.c_str())) if (k == p.key) return &p; return nullptr; }
}  // namespace
double Building::get(const std::string& key) const {
    const auto it = params.find(key);
    const BuildingParam* p = paramOf(kind, key);
    return it != params.end() ? it->second : p ? p->def : 0;
}
Color Building::color(const std::string& part) const { const auto it = colors.find(part); const BuildingPart* p = partOf(kind, part); return it != colors.end() ? it->second : p ? p->color : Color{}; }
std::string Building::pattern(const std::string& part) const { const auto it = patterns.find(part); const BuildingPart* p = partOf(kind, part); return it != patterns.end() ? it->second : p ? p->pattern : ""; }
Json Building::toJson() const {
    Json o = Json::object(), a = Json::object(), c = Json::object(), t = Json::object(), q = Json::object();
    for (const auto& [k, v] : params) a.set(k, v);
    for (const auto& [k, v] : colors) c.set(k, colorToJson(v));
    for (const auto& [k, v] : patterns) t.set(k, v);
    for (const auto& [k, v] : open) q.set(k, v);
    if (!kind.empty()) o.set("kind", kind);
    o.set("params", std::move(a));
    if (!colors.empty()) o.set("colors", std::move(c));
    if (!patterns.empty()) o.set("patterns", std::move(t));
    if (!open.empty()) o.set("open", std::move(q));
    if (!sign.empty()) o.set("sign", sign);
    if (land) o.set("land", land->toJson());
    return o;
}
Building Building::fromJson(const Json& j) {
    Building b;
    b.kind = j.string("kind", "");
    bool known = false;
    for (const BuildingKind& k : buildingKinds()) known |= b.kind == k.key;
    if (!known) bad(tr("clase desconocida: ") + b.kind);
    if (!j["params"].isNull())
        for (const auto& [k, v] : j["params"].members()) {
            const BuildingParam* p = paramOf(b.kind, k);
            if (!p) bad(tr("parámetro desconocido: ") + k);
            const double x = v.number();
            if (!(x >= p->lo - 1e-9 && x <= p->hi + 1e-9)) bad(tr("valor fuera de rango en ") + k);
            b.params[k] = x;
        }
    if (!j["colors"].isNull()) for (const auto& [k, v] : j["colors"].members()) { if (!partOf(b.kind, k)) bad(tr("parte desconocida: ") + k); b.colors[k] = colorFromJson(v, {}); }
    if (!j["patterns"].isNull()) for (const auto& [k, v] : j["patterns"].members()) { if (!partOf(b.kind, k)) bad(tr("parte desconocida: ") + k); b.patterns[k] = v.string(); }
    if (!j["open"].isNull()) for (const auto& [k, v] : j["open"].members()) b.open[k] = std::clamp(v.number(), 0.0, 1.0);
    b.sign = j.string("sign", "");
    if (b.sign.size() > 200) bad(tr("rótulo demasiado largo"));
    if (b.kind == "terreno") b.land = std::make_shared<const Terrain>(j["land"].isNull() ? Terrain{} : Terrain::fromJson(j["land"]));
    return b;
}
std::vector<Node> buildingNodes(const Building& b) {
    if (b.kind == "terreno") return terrainNodes(b.land ? *b.land : Terrain{});
    if (!b.kind.empty() || b.get("corte") < 0.5) return b.kind.empty() ? Builder(b).run() : b.kind == "habitacion" ? Builder(b).room() : natureNodes(b);
    // Casa de muñecas: la fachada que da a la cámara y el tejado visto desde arriba no se dibujan.
    std::vector<Node> made = Builder(b).run();
    for (Node& n : made) {
        n.airy = true;
        const auto starts = [&](const char* s) { return n.name.rfind(s, 0) == 0; };
        if (starts("fachada ")) n.cut = Node::Cut::FromFront;
        else if (starts("tejad") || starts("techo") || starts("alero ")) n.cut = Node::Cut::FromAbove;
    }
    return made;
}

void setBuilding(Scene& s, Id root, const Building& b) {
    const std::vector<Node> made = buildingNodes(b);
    s.find(root)->building = std::make_shared<const Building>(b);
    if (b.kind == "terreno") s.find(root)->locked = true;       // un clic en el suelo no lo elige
    std::unordered_map<std::string, Id> have;
    for (const Node& n : s.nodes()) if (n.made && s.unitOf(n.id) == root) have.emplace(n.name, n.id);
    std::vector<Id> ids{root};
    std::unordered_set<Id> keep;
    const double k = s.find(root)->size;
    for (const Node& m : made) {
        Node n = m;
        n.parent = ids.at(m.parent);
        n.local.pos = n.local.pos * k;
        scaleShape(n, k);
        const auto it = have.find(n.name);
        if (it == have.end()) ids.push_back(s.add(std::move(n)));
        else {
            n.id = it->second;
            Node& old = *s.find(n.id);
            n.visible = old.visible;
            ids.push_back(n.id);
            old = std::move(n);
        }
        keep.insert(ids.back());
    }
    // Lo que el usuario unió a una pieza que ya no existe se queda en su sitio, unido al edificio.
    std::vector<Id> gone, loose;
    for (const auto& [name, id] : have) if (!keep.count(id)) gone.push_back(id);
    if (!gone.empty()) {
        const std::unordered_set<Id> dead(gone.begin(), gone.end());
        for (const Node& n : s.nodes()) if (!n.made && dead.count(n.parent)) loose.push_back(n.id);
        for (const Id id : loose) s.reparent(id, root);
        s.prune(dead);
    }
    s.reorder();
}
Id openingOf(const Scene& s, Id piece) {
    const Node* u = s.find(s.unitOf(piece));
    if (!u || !u->building) return 0;
    for (const Node* n = s.find(piece); n && n->made; n = s.find(n->parent))
        for (const char* k : {"puerta ", "ventana ", "portón "})
            if (n->name.rfind(k, 0) == 0 && n->name.find(" · ") == std::string::npos) return n->id;
    return 0;
}
double openness(const Scene& s, Id opening) {
    const Node* n = s.find(opening);
    const Node* u = n ? s.find(s.unitOf(opening)) : nullptr;
    if (!u || !u->building) return 0;
    const auto it = u->building->open.find(n->name);
    return it != u->building->open.end() ? it->second : u->building->get(n->name.rfind("puerta", 0) == 0 ? "puertas_abiertas" : n->name.rfind("ventana", 0) == 0 ? "ventanas_abiertas" : "garajes_abiertos");
}
}  // namespace art
