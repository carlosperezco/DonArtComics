#include "artcore/i18n.hpp"
#include "text.hpp"
#include <algorithm>
#include <cmath>
using art::tr;
namespace comic {
using art::Polyline;
namespace {
double norm(double x, double y) { return std::sqrt(x * x + y * y); }  // std::hypot varía entre sistemas
constexpr double kMmPerPt = 25.4 / 72;
// Parte de la caja que ocupa el rectángulo de texto dentro de cada forma.
double inner(Balloon b) { return b == Balloon::Caption || b == Balloon::None ? 1.0 : b == Balloon::Speech || b == Balloon::Whisper ? 0.77 : 0.72; }
double pad(const Text& t) { return t.balloon == Balloon::None ? 0 : t.balloon == Balloon::Caption ? 1.8 : 0.8; }

std::string shown(const Text& t) {
    if (!t.upper) return t.text;
    std::string o;
    for (size_t i = 0; i < t.text.size(); ++i) {
        const auto c = static_cast<unsigned char>(t.text[i]);
        if (c >= 'a' && c <= 'z') o += char(c - 32);
        else if (c == 0xC3 && i + 1 < t.text.size()) {  // à..þ -> À..Þ, salvo ß y ÷
            const auto d = static_cast<unsigned char>(t.text[++i]);
            o += char(c);
            o += char(d >= 0xA0 && d <= 0xBE && d != 0xB7 ? d - 0x20 : d);
        } else o += char(c);
    }
    return o;
}
Vec2 center(const Rect& r) { return {r.x + r.w / 2, r.y + r.h / 2}; }
Vec2 turn(Vec2 p, Vec2 c, double deg) {
    const auto [s, k] = art::det::sincos(art::rad(deg));
    const double x = p.x - c.x, y = p.y - c.y;
    return {c.x + x * k + y * s, c.y - x * s + y * k};  // Y hacia abajo: antihorario en pantalla
}
Polyline circle(Vec2 c, double r) {
    Polyline p;
    for (int i = 0; i < 40; ++i) { const auto [s, k] = art::det::sincos(2 * art::kPi * i / 40); p.push_back({c.x + r * k, c.y + r * s}); }
    return p;
}
// signo(v)·|v|^0.8 (superelipse), sin std::pow: raíz quinta de v^4 por Newton.
double spow(double v) {
    const double a = std::fabs(v);
    if (a < 1e-12) return 0;
    const double q = a * a * a * a;
    double r = 1;
    for (int i = 0; i < 60; ++i) r = r - (r * r * r * r * r - q) / (5 * r * r * r * r);
    return v < 0 ? -r : r;
}
// Contorno en el sentido de las agujas, para que las uniones se sumen al rellenar.
void clockwise(Polyline& p) {
    double a = 0;
    for (size_t i = 0; i < p.size(); ++i) { const Vec2 u = p[i], v = p[(i + 1) % p.size()]; a += u.x * v.y - v.x * u.y; }
    if (a < 0) std::reverse(p.begin(), p.end());
}
std::vector<Polyline> balloonOutline(const Text& t) {
    std::vector<Polyline> out;
    const Rect b = t.box;
    const Vec2 c = center(b);
    const double rx = b.w / 2, ry = b.h / 2;
    if (t.balloon == Balloon::Caption) out.push_back({{b.x, b.y}, {b.x + b.w, b.y}, {b.x + b.w, b.y + b.h}, {b.x, b.y + b.h}});
    if (t.balloon == Balloon::Speech || t.balloon == Balloon::Whisper) {
        Polyline p;
        for (int i = 0; i < 144; ++i) { const auto [s, k] = art::det::sincos(2 * art::kPi * i / 144); p.push_back({c.x + rx * spow(k), c.y + ry * spow(s)}); }
        out.push_back(std::move(p));
    }
    if (t.balloon == Balloon::Shout) {
        const int n = std::clamp(int((rx + ry) * 0.9), 10, 40);
        Polyline p;
        for (int i = 0; i < 2 * n; ++i) {
            const auto [s, k] = art::det::sincos(art::kPi * i / n);
            const double r = i % 2 ? 0.80 : 1.0 + 0.08 * art::smoothNoise(i * 1.7, 3.1);
            p.push_back({c.x + rx * r * k, c.y + ry * r * s});
        }
        out.push_back(std::move(p));
    }
    if (t.balloon == Balloon::Thought) {
        const int n = std::clamp(int((rx + ry) * 0.42), 8, 24);
        Polyline core;
        for (int i = 0; i < n; ++i) {
            const auto [s, k] = art::det::sincos(2 * art::kPi * i / n);
            const Vec2 q{c.x + rx * 0.82 * k, c.y + ry * 0.82 * s};
            core.push_back(q);
            const auto [s2, k2] = art::det::sincos(2 * art::kPi * (i + 1) / n);
            const double d = norm(rx * 0.82 * (k2 - k), ry * 0.82 * (s2 - s));
            out.push_back(circle(q, std::max(d * 0.62, std::min(rx, ry) * 0.18)));
        }
        out.push_back(std::move(core));
    }
    if (t.angle != 0) for (Polyline& p : out) for (Vec2& v : p) v = turn(v, c, t.angle);
    if (t.hasTail && t.balloon != Balloon::Caption) {
        const double dx = t.tail.x - c.x, dy = t.tail.y - c.y, d = norm(dx, dy);
        const double u = d > 0 ? dx / d : 0, v = d > 0 ? dy / d : 1;
        const double edge = 1 / std::sqrt(u * u / (rx * rx) + v * v / (ry * ry));  // radio de la elipse en esa dirección
        if (d > edge * 1.02) {
            if (t.balloon == Balloon::Thought) {
                for (int i = 0; i < 3; ++i) {
                    const double f = (i + 0.7) / 3, r = std::min(rx, ry) * (0.17 - 0.045 * i);
                    const double q = edge + (d - edge) * f;
                    out.push_back(circle({c.x + u * q, c.y + v * q}, std::max(r, 0.4)));
                }
            } else {
                const double w = std::min({rx, ry, 9.0}) * 0.32, bend = std::min(d - edge, 12.0) * 0.12;
                const Vec2 a{c.x + u * edge * 0.6 - v * w, c.y + v * edge * 0.6 + u * w}, e{c.x + u * edge * 0.6 + v * w, c.y + v * edge * 0.6 - u * w};
                const double m = (edge * 0.6 + d) / 2;
                const Vec2 q1{c.x + u * m - v * (w * 0.45 + bend), c.y + v * m + u * (w * 0.45 + bend)}, q2{c.x + u * m + v * (w * 0.45 - bend), c.y + v * m - u * (w * 0.45 - bend)};
                Polyline p;
                const auto curve = [&](Vec2 s, Vec2 k, Vec2 f) {
                    for (int i = 0; i <= 14; ++i) { const double z = i / 14.0, y = 1 - z; p.push_back({y * y * s.x + 2 * y * z * k.x + z * z * f.x, y * y * s.y + 2 * y * z * k.y + z * z * f.y}); }
                };
                curve(a, q1, t.tail);
                curve(t.tail, q2, e);
                out.push_back(std::move(p));
            }
        }
    }
    for (Polyline& p : out) clockwise(p);
    return out;
}
std::vector<Polyline> dashes(const std::vector<Polyline>& in, double on, double off) {
    std::vector<Polyline> out;
    for (const Polyline& p : in) {
        double left = on;
        bool draw = true;
        out.push_back({p[0]});
        for (size_t i = 0; i < p.size(); ++i) {
            Vec2 a = p[i];
            const Vec2 b = p[(i + 1) % p.size()];
            double l = norm(b.x - a.x, b.y - a.y);
            while (l > left) {
                const double f = left / l;
                a = {a.x + (b.x - a.x) * f, a.y + (b.y - a.y) * f};
                l -= left;
                if (draw) out.back().push_back(a); else out.push_back({a});
                draw = !draw;
                left = draw ? on : off;
            }
            left -= l;
            if (draw) out.back().push_back(b);
        }
    }
    return out;
}
}  // namespace

bool Text::contains(Vec2 p) const {
    const Vec2 q = turn(p, center(box), -angle);
    return q.x >= box.x && q.x <= box.x + box.w && q.y >= box.y && q.y <= box.y + box.h;
}
Text Text::make(Balloon b, const Rect& r) {
    Text t;
    t.balloon = b;
    t.box = r;
    t.tail = {r.x + r.w * 0.35, r.y + r.h + 9};
    t.text = b == Balloon::Thought ? "Hmm…" : b == Balloon::Shout ? tr("¡Eh!") : b == Balloon::Caption ? tr("Mientras tanto…") : b == Balloon::None ? tr("¡GUAU!") : tr("Hola");
    if (b == Balloon::Caption) { t.fill = {255, 244, 200}; t.hasTail = false; t.align = 0; }
    if (b == Balloon::None) {
        t.font = "Bangers";
        t.size = 36;
        t.hasTail = false;
        t.color = {255, 214, 60};
        t.lineWidth = 0.9;
    }
    return t;
}
void Text::fit(const art::FontBook& fonts) {
    if (!autoHeight) return;
    const double k = inner(balloon), w = box.w * k - 2 * pad(*this);
    const art::TextLayout l = art::layoutText(*fonts.get(font), shown(*this), size * kMmPerPt, std::max(w, 1.0), align, spacing);
    box.h = (l.height + 2 * pad(*this)) / k;
    const double flat = balloon == Balloon::Shout ? 0.5 : balloon == Balloon::Thought ? 0.42 : k < 1 ? 0.34 : 0;
    box.h = std::max(box.h, box.w * flat);  // un globo muy aplastado no se lee como tal
}
std::vector<Shape> textShapes(const Text& t, const art::FontBook& fonts) {
    std::vector<Shape> out;
    if (t.balloon != Balloon::None) {
        // Línea al doble de grosor y relleno encima: las piezas que se solapan
        // (globo, cola, burbujas) quedan unidas sin calcular la unión.
        const std::vector<Polyline> o = balloonOutline(t);
        if (t.lineWidth > 0) {
            if (t.balloon == Balloon::Whisper) out.push_back({dashes(o, 1.6, 1.2), t.line, 2 * t.lineWidth, false});
            else out.push_back({o, t.line, 2 * t.lineWidth, true});
        }
        out.push_back({o, t.fill, 0, true});
    }
    const double k = inner(t.balloon), w = std::max(t.box.w * k - 2 * pad(t), 1.0);
    art::TextLayout l = art::layoutText(*fonts.get(t.font), shown(t), t.size * kMmPerPt, w, t.align, t.spacing);
    const Vec2 c = center(t.box);
    for (Polyline& p : l.outline)
        for (Vec2& v : p) v = turn({c.x - w / 2 + v.x, c.y - l.height / 2 + v.y}, c, t.angle);
    if (l.outline.empty()) return out;
    if (t.balloon == Balloon::None && t.lineWidth > 0) out.push_back({l.outline, t.line, 2 * t.lineWidth, true});
    out.push_back({std::move(l.outline), t.color, 0, true});
    return out;
}
Coverage coverage(const Shape& s, double k, double ox, double oy, int width, int height) {
    Coverage out;
    double x0 = 1e30, y0 = 1e30, x1 = -1e30, y1 = -1e30;
    std::vector<Polyline> ls = s.lines;
    for (Polyline& p : ls)
        for (Vec2& v : p) {
            v = {v.x * k + ox, v.y * k + oy};
            x0 = std::min(x0, v.x); y0 = std::min(y0, v.y); x1 = std::max(x1, v.x); y1 = std::max(y1, v.y);
        }
    const double half = s.stroke * k / 2, reach = half + 1.5;
    const int xa = int(std::max(0.0, std::floor(x0 - reach))), xb = int(std::min(double(width), std::ceil(x1 + reach)));
    const int ya = int(std::max(0.0, std::floor(y0 - reach))), yb = int(std::min(double(height), std::ceil(y1 + reach)));
    if (xa >= xb || ya >= yb) return out;
    const int w = xb - xa, h = yb - ya;
    out = {xa, ya, w, h, std::vector<float>(size_t(w) * size_t(h), 0.f)};
    std::vector<float>& cover = out.a;
    if (s.stroke > 0) {
        std::vector<float> dist(cover.size(), float(reach * reach));
        for (const Polyline& p : ls)
            for (size_t i = 0; i + (s.closed ? 0 : 1) < p.size(); ++i) {
                const Vec2 a = p[i], b = p[(i + 1) % p.size()], d{b.x - a.x, b.y - a.y};
                const double l2 = d.x * d.x + d.y * d.y;
                const int u0 = std::max(xa, int(std::floor(std::min(a.x, b.x) - reach))), u1 = std::min(xb, int(std::ceil(std::max(a.x, b.x) + reach)));
                const int v0 = std::max(ya, int(std::floor(std::min(a.y, b.y) - reach))), v1 = std::min(yb, int(std::ceil(std::max(a.y, b.y) + reach)));
                for (int y = v0; y < v1; ++y)
                    for (int x = u0; x < u1; ++x) {
                        const double qx = x + 0.5 - a.x, qy = y + 0.5 - a.y, t = l2 > 0 ? std::clamp((qx * d.x + qy * d.y) / l2, 0.0, 1.0) : 0;
                        const double ex = qx - d.x * t, ey = qy - d.y * t;
                        float& f = dist[size_t(y - ya) * size_t(w) + size_t(x - xa)];
                        f = std::min(f, float(ex * ex + ey * ey));
                    }
            }
        for (size_t i = 0; i < cover.size(); ++i) cover[i] = float(std::clamp(half - std::sqrt(double(dist[i])) + 0.5, 0.0, 1.0));
    } else {
        // Regla de giro no nulo: 5 subfilas por píxel y cobertura horizontal exacta.
        constexpr int kSub = 5;
        std::vector<std::vector<std::pair<double, int>>> rows(size_t(h) * kSub);
        for (const Polyline& p : ls)
            for (size_t i = 0; i < p.size(); ++i) {
                const Vec2 a = p[i], b = p[(i + 1) % p.size()];
                if (a.y == b.y) continue;
                const Vec2 u = a.y < b.y ? a : b, v = a.y < b.y ? b : a;
                const int r0 = std::max(0, int(std::ceil((u.y - ya) * kSub - 0.5))), r1 = std::min(h * kSub, int(std::ceil((v.y - ya) * kSub - 0.5)));
                for (int r = r0; r < r1; ++r) {
                    const double y = ya + (r + 0.5) / kSub;
                    rows[size_t(r)].push_back({u.x + (v.x - u.x) * (y - u.y) / (v.y - u.y), a.y < b.y ? 1 : -1});
                }
            }
        for (int r = 0; r < h * kSub; ++r) {
            auto& q = rows[size_t(r)];
            std::sort(q.begin(), q.end());
            float* line = &cover[size_t(r / kSub) * size_t(w)];
            int wind = 0;
            for (size_t i = 0; i + 1 < q.size(); ++i) {
                wind += q[i].second;
                if (!wind) continue;
                const double a = std::max(q[i].first - xa, 0.0), b = std::min(q[i + 1].first - xa, double(w));
                if (b <= a) continue;
                const int i0 = int(a), i1 = std::min(int(b), w - 1);
                if (i0 >= i1) { line[i0] += float((b - a) / kSub); continue; }
                line[i0] += float((i0 + 1 - a) / kSub);
                for (int x = i0 + 1; x < i1; ++x) line[x] += float(1.0 / kSub);
                line[i1] += float((b - i1) / kSub);
            }
        }
    }
    for (float& v : cover) v = std::min(v, 1.f);
    return out;
}
void paint(art::Image& im, const Coverage& s, art::Color color, double opacity) {
    const double c[3] = {double(color.r), double(color.g), double(color.b)};
    for (int y = 0; y < s.h; ++y)
        for (int x = 0; x < s.w; ++x) {
            const double a = double(s.a[size_t(y) * size_t(s.w) + size_t(x)]) * opacity;
            if (a <= 0) continue;
            uint8_t* o = &im.rgb[(size_t(y + s.y) * size_t(im.width) + size_t(x + s.x)) * 3];
            for (int q = 0; q < 3; ++q) o[q] = uint8_t(o[q] + (c[q] - o[q]) * a + 0.5);
        }
}
void paint(art::Image& im, const Shape& s, double k, double ox, double oy) {
    paint(im, coverage(s, k, ox, oy, im.width, im.height), s.color, 1);
}
}  // namespace comic
