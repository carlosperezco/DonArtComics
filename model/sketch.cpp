#include "artcore/i18n.hpp"
#include "sketch.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
using art::tr;
namespace comic {
using art::Json;
namespace {
[[noreturn]] void bad(const char* m) { throw std::runtime_error(std::string("dibujo: ") + m); }
double len(Vec2 a, Vec2 b) { const double x = a.x - b.x, y = a.y - b.y; return std::sqrt(x * x + y * y); }
Vec2 mix(Vec2 a, Vec2 b, double t) { return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t}; }
constexpr double kMaxLocal = 1e6;           // 10 m
constexpr const char* kKinds[] = {"line", "area", "erase"};
}  // namespace

bool Sketch::empty() const {
    return std::all_of(layers.begin(), layers.end(), [](const Layer& l) { return l.strokes.empty(); });
}
InkPoint Placement::local(Vec2 p, double pressure) const {
    const auto q = [](double v) { return int32_t(std::floor(std::clamp(v * 100, -kMaxLocal, kMaxLocal) + 0.5)); };
    return {q((p.x - x) / scale), q((p.y - y) / scale), uint8_t(std::clamp(pressure, 0.0, 1.0) * 255 + 0.5)};
}
Placement placement(const Sketch& s, const Rect& r) {
    return {r.x + r.w / 2, r.y + r.h / 2, s.height > 0 ? r.h / s.height : 1};
}
Shape strokeShape(const Stroke& s, const Placement& at) {
    Shape out;
    out.color = s.color;
    if (s.points.empty()) return out;
    struct Dab { Vec2 at; double r; };
    std::vector<Dab> dabs;
    const size_t n = s.points.size();
    const double half = s.width * at.scale / 2;
    const auto dab = [&](size_t i) { return Dab{at.page(s.points[i]), std::max(half * s.points[i].w / 255, 0.02)}; };
    for (size_t i = 0; i < n; ++i) {
        const Dab b = dab(i);
        dabs.push_back(b);
        if (i + 1 == n) break;
        // Curva de Catmull-Rom entre los puntos guardados.
        const Dab c = dab(i + 1);
        const Vec2 a = at.page(s.points[i ? i - 1 : 0]), d = at.page(s.points[std::min(i + 2, n - 1)]);
        const int parts = std::clamp(int(len(b.at, c.at) / 0.25), 1, 24);
        for (int k = 1; k < parts; ++k) {
            const double t = double(k) / parts, t2 = t * t, t3 = t2 * t;
            const auto f = [&](double p0, double p1, double p2, double p3) {
                return 0.5 * (2 * p1 + (p2 - p0) * t + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t2 + (3 * p1 - p0 - 3 * p2 + p3) * t3);
            };
            dabs.push_back({{f(a.x, b.at.x, c.at.x, d.x), f(a.y, b.at.y, c.at.y, d.y)}, b.r + (c.r - b.r) * t});
        }
    }
    if (s.kind == Stroke::Kind::Area) {
        art::Polyline line;
        for (const Dab& d : dabs) line.push_back(d.at);
        out.lines.push_back(std::move(line));
        return out;
    }
    // Discos unidos por trapecios, todos con el mismo sentido de giro: con la
    // regla de giro no nulo, el conjunto es una sola mancha.
    for (size_t i = 0; i < dabs.size(); ++i) {
        const Dab& d = dabs[i];
        // Un disco intermedio solo hace falta si la línea gira o es gruesa.
        const int sides = std::clamp(int(7 + d.r * 14), 8, 40);
        art::Polyline disc;
        for (int k = 0; k < sides; ++k) {
            const auto [sn, cs] = art::det::sincos(2 * art::kPi * k / sides);
            disc.push_back({d.at.x + d.r * cs, d.at.y + d.r * sn});
        }
        out.lines.push_back(std::move(disc));
        if (i + 1 == dabs.size()) break;
        const Dab& e = dabs[i + 1];
        const double l = len(d.at, e.at);
        if (l < 1e-9) continue;
        const double nx = (e.at.y - d.at.y) / l, ny = -(e.at.x - d.at.x) / l;
        out.lines.push_back({{d.at.x + nx * d.r, d.at.y + ny * d.r}, {e.at.x + nx * e.r, e.at.y + ny * e.r},
                             {e.at.x - nx * e.r, e.at.y - ny * e.r}, {d.at.x - nx * d.r, d.at.y - ny * d.r}});
    }
    return out;
}

void Pen::add(Vec2 p, double pressure) {
    if (pressure >= 0) pressed_ = true;
    if (!raw_.empty() && len(raw_.back().at, p) < 0.01) {
        raw_.back().pressure = std::max(raw_.back().pressure, pressure);
        return;
    }
    raw_.push_back({p, pressure});
}
void Pen::straight(Vec2 p, double pressure) {
    if (raw_.empty()) { add(p, pressure); return; }
    for (const Raw& r : raw_) pressure = std::max(pressure, r.pressure);
    raw_.resize(1);
    raw_[0].pressure = pressure;                // la recta lleva el mismo grosor de punta a punta
    add(p, pressure);
}
Stroke Pen::stroke(const Placement& at) const {
    Stroke s = base_;
    if (raw_.empty()) return s;
    // 1. Puntos a la misma distancia: el resultado no depende de la velocidad.
    const double step = std::max(o_.grain, 0.02);
    std::vector<Raw> p{raw_[0]};
    double left = step;
    for (size_t i = 0; i + 1 < raw_.size(); ++i) {
        const double l = len(raw_[i].at, raw_[i + 1].at);
        double from = 0;
        while (l - from >= left) {
            from += left;
            const double t = from / l;
            p.push_back({mix(raw_[i].at, raw_[i + 1].at, t), raw_[i].pressure + (raw_[i + 1].pressure - raw_[i].pressure) * t});
            left = step;
            if (p.size() > 60000) break;
        }
        left -= l - from;
        if (p.size() > 60000) break;
    }
    if (len(p.back().at, raw_.back().at) > step * 0.2) p.push_back(raw_.back());
    // 2. Suavizado: media de los vecinos, sin mover las puntas.
    const int reach = int(o_.smooth * 14 + 0.5);
    if (reach > 0 && p.size() > 2) {
        for (int pass = 0; pass < 2; ++pass) {
            const std::vector<Raw> q = p;
            const long n = long(q.size());
            for (long i = 0; i < n; ++i) {
                const long r = std::min<long>({reach, i, n - 1 - i});
                Vec2 m{0, 0};
                for (long k = i - r; k <= i + r; ++k) { m.x += q[size_t(k)].at.x; m.y += q[size_t(k)].at.y; }
                const double c = double(2 * r + 1);
                p[size_t(i)].at = {m.x / c, m.y / c};
                const long rp = std::min<long>({4, i, n - 1 - i});
                double w = 0;
                for (long k = i - rp; k <= i + rp; ++k) w += q[size_t(k)].pressure;
                p[size_t(i)].pressure = w / double(2 * rp + 1);
            }
        }
    }
    // 3. Grosor: por presión o, sin ella, con las puntas afinadas.
    const double total = step * double(p.size()), tip = std::min(total * 0.35, std::max(4.0, base_.width * 8));
    const bool line = s.kind == Stroke::Kind::Line;
    s.points.clear();
    for (size_t i = 0; i < p.size(); ++i) {
        double w = 1;
        if (line && pressed_) w = o_.thin + (1 - o_.thin) * std::clamp(p[i].pressure, 0.0, 1.0);
        else if (line && o_.taper && p.size() > 4) {
            const double d = std::min(double(i), double(p.size() - 1 - i)) * step / tip;
            if (d < 1) w = o_.thin + (1 - o_.thin) * std::sqrt(d * (2 - d));
        }
        // Se guarda uno de cada pocos puntos: entre ellos pasa una curva.
        const size_t keep = o_.smooth > 0.2 ? 3 : 2;
        if (i % keep && i + 1 != p.size()) continue;
        s.points.push_back(at.local(p[i].at, w));
    }
    s.width = base_.width / at.scale;
    return s;
}

Json sketchToJson(const Sketch& s) {
    Json o = Json::object(), ls = Json::array();
    o.set("height", s.height);
    char hex[17];
    std::snprintf(hex, sizeof hex, "%016llx", static_cast<unsigned long long>(s.seen));
    o.set("seen", std::string(hex));
    for (const Layer& l : s.layers) {
        Json k = Json::object(), ss = Json::array();
        k.set("name", l.name); k.set("visible", l.visible); k.set("drafts", l.drafts);
        for (const auto& t : l.strokes) {
            Json q = Json::object(), p = Json::array();
            q.set("kind", kKinds[int(t->kind)]);
            if (t->kind != Stroke::Kind::Erase) { q.set("color", art::colorToJson(t->color)); q.set("opacity", t->opacity); }
            q.set("width", t->width);
            int32_t x = 0, y = 0;                       // cada punto, respecto al anterior
            for (const InkPoint& v : t->points) { p.push(double(v.x - x)); p.push(double(v.y - y)); p.push(int(v.w)); x = v.x; y = v.y; }
            q.set("points", std::move(p));
            ss.push(std::move(q));
        }
        k.set("strokes", std::move(ss));
        ls.push(std::move(k));
    }
    o.set("layers", std::move(ls));
    return o;
}
Sketch sketchFromJson(const Json& j) {
    Sketch s;
    if (j.isNull()) return s;
    s.height = j.number("height", 0);
    if (!(s.height > 0 && s.height < 1e5)) bad(tr("altura no válida"));
    s.seen = std::strtoull(j.string("seen", "0").c_str(), nullptr, 16);
    for (const Json& k : j["layers"].items()) {
        Layer l;
        l.name = k.string("name", "Capa");
        l.visible = k.boolean("visible", true);
        l.drafts = k.boolean("drafts", false);
        for (const Json& q : k["strokes"].items()) {
            auto t = std::make_shared<Stroke>();
            const std::string kind = q.string("kind", "line");
            const auto at = std::find(std::begin(kKinds), std::end(kKinds), kind);
            if (at == std::end(kKinds)) bad(tr("tipo de trazo desconocido"));
            t->kind = Stroke::Kind(at - std::begin(kKinds));
            t->color = art::colorFromJson(q["color"], t->color);
            t->opacity = q.number("opacity", 1);
            t->width = q.number("width", t->width);
            if (!(t->opacity >= 0 && t->opacity <= 1 && t->width > 0 && t->width < 1e4)) bad(tr("trazo fuera de rango"));
            const auto& p = q["points"].items();
            if (p.empty() || p.size() % 3 || p.size() > 600000) bad(tr("puntos no válidos"));
            double x = 0, y = 0;
            for (size_t i = 0; i < p.size(); i += 3) {
                x += p[i].number(); y += p[i + 1].number();
                const double w = p[i + 2].number();
                if (!(std::fabs(x) <= kMaxLocal && std::fabs(y) <= kMaxLocal && w >= 0 && w <= 255)) bad(tr("punto fuera de rango"));
                t->points.push_back({int32_t(x), int32_t(y), uint8_t(w)});
            }
            l.strokes.push_back(std::move(t));
        }
        s.layers.push_back(std::move(l));
    }
    return s;
}
}  // namespace comic
