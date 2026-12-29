#include "artcore/i18n.hpp"
#include "picture.hpp"
#include <algorithm>
#include <cmath>
using art::tr;
namespace comic {
namespace {
struct Level { int w, h; std::vector<float> px; };  // RGBA premultiplicado
Level half(const Level& a) {
    Level b{std::max(1, a.w / 2), std::max(1, a.h / 2), {}};
    b.px.resize(size_t(b.w) * size_t(b.h) * 4);
    // Media por superficie: también es correcta con medidas impares.
    const double sx = double(a.w) / b.w, sy = double(a.h) / b.h;
    for (int y = 0; y < b.h; ++y)
        for (int x = 0; x < b.w; ++x) {
            const double x0 = x * sx, x1 = x0 + sx, y0 = y * sy, y1 = y0 + sy;
            double sum[4] = {}, area = 0;
            for (int v = int(y0); v < a.h && v < y1; ++v)
                for (int u = int(x0); u < a.w && u < x1; ++u) {
                    const double f = (std::min(x1, u + 1.0) - std::max(x0, double(u))) * (std::min(y1, v + 1.0) - std::max(y0, double(v)));
                    const float* s = &a.px[(size_t(v) * size_t(a.w) + size_t(u)) * 4];
                    for (int q = 0; q < 4; ++q) sum[q] += double(s[q]) * f;
                    area += f;
                }
            for (int q = 0; q < 4; ++q) b.px[(size_t(y) * size_t(b.w) + size_t(x)) * 4 + size_t(q)] = float(sum[q] / area);
        }
    return b;
}
// Los visores mezclan el color de los píxeles transparentes al reducir. Se les
// da el de sus vecinos visibles para que no aparezca un borde oscuro.
void spreadColor(art::Image& im, const std::vector<uint8_t>& alpha) {
    const int w = im.width, h = im.height;
    std::vector<uint8_t> known(alpha.size()), next;
    for (size_t i = 0; i < alpha.size(); ++i) known[i] = alpha[i] > 0;
    for (int pass = 0; pass < 8; ++pass) {
        next = known;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const size_t i = size_t(y) * size_t(w) + size_t(x);
                if (known[i]) continue;
                int sum[3] = {}, n = 0;
                for (int v = std::max(0, y - 1); v <= std::min(h - 1, y + 1); ++v)
                    for (int u = std::max(0, x - 1); u <= std::min(w - 1, x + 1); ++u) {
                        const size_t k = size_t(v) * size_t(w) + size_t(u);
                        if (!known[k]) continue;
                        for (size_t q = 0; q < 3; ++q) sum[q] += im.rgb[k * 3 + q];
                        ++n;
                    }
                if (!n) continue;
                for (size_t q = 0; q < 3; ++q) im.rgb[i * 3 + q] = uint8_t(sum[q] / n);
                next[i] = 1;
            }
        known.swap(next);
    }
}
}  // namespace
Vec2 rotated(Vec2 p, Vec2 c, double deg) {
    const auto [s, k] = art::det::sincos(art::rad(deg));
    const double x = p.x - c.x, y = p.y - c.y;
    return {c.x + x * k + y * s, c.y - x * s + y * k};
}
bool Picture::contains(Vec2 p) const {
    const Vec2 q = rotated(p, {box.x + box.w / 2, box.y + box.h / 2}, -angle);
    return q.x >= box.x && q.x <= box.x + box.w && q.y >= box.y && q.y <= box.y + box.h;
}
void paint(art::Image& im, const Picture& p, const Asset& a, double k, double ox, double oy) {
    const double w = p.box.w * k, h = p.box.h * k;
    if (w < 0.5 || h < 0.5 || p.opacity <= 0) return;
    const Vec2 c{(p.box.x + p.box.w / 2) * k + ox, (p.box.y + p.box.h / 2) * k + oy};
    double x0 = 1e30, y0 = 1e30, x1 = -1e30, y1 = -1e30;
    for (int i = 0; i < 4; ++i) {
        const Vec2 q = rotated({c.x + (i & 1 ? w : -w) / 2, c.y + (i >> 1 ? h : -h) / 2}, c, p.angle);
        x0 = std::min(x0, q.x); y0 = std::min(y0, q.y); x1 = std::max(x1, q.x); y1 = std::max(y1, q.y);
    }
    const int xa = int(std::max(0.0, std::floor(x0 - 1))), xb = int(std::min(double(im.width), std::ceil(x1 + 1)));
    const int ya = int(std::max(0.0, std::floor(y0 - 1))), yb = int(std::min(double(im.height), std::ceil(y1 + 1)));
    if (xa >= xb || ya >= yb) return;
    const art::Bitmap& src = a.image;
    Level l{src.width, src.height, {}};
    l.px.resize(src.rgba.size());
    for (size_t i = 0; i < src.rgba.size(); i += 4) {
        const float f = float(src.rgba[i + 3]) / 255.f;
        for (size_t q = 0; q < 3; ++q) l.px[i + q] = float(src.rgba[i + q]) * f;
        l.px[i + 3] = f;
    }
    while (l.w > 1 && l.h > 1 && (l.w > w * 1.8 || l.h > h * 1.8)) l = half(l);  // evita el muaré al reducir
    const auto [s, co] = art::det::sincos(art::rad(p.angle));
    for (int y = ya; y < yb; ++y)
        for (int x = xa; x < xb; ++x) {
            const double px = x + 0.5 - c.x, py = y + 0.5 - c.y;
            double u = px * co - py * s + w / 2;
            const double v = px * s + py * co + h / 2;
            const double edge = std::clamp(std::min({u, w - u, v, h - v}) + 0.5, 0.0, 1.0);
            if (edge <= 0) continue;
            if (p.flip) u = w - u;
            const double fx = std::clamp(u / w * l.w - 0.5, 0.0, double(l.w - 1)), fy = std::clamp(v / h * l.h - 0.5, 0.0, double(l.h - 1));
            const int ix = int(fx), iy = int(fy), jx = std::min(ix + 1, l.w - 1), jy = std::min(iy + 1, l.h - 1);
            const double tx = fx - ix, ty = fy - iy;
            const float* q00 = &l.px[(size_t(iy) * size_t(l.w) + size_t(ix)) * 4];
            const float* q10 = &l.px[(size_t(iy) * size_t(l.w) + size_t(jx)) * 4];
            const float* q01 = &l.px[(size_t(jy) * size_t(l.w) + size_t(ix)) * 4];
            const float* q11 = &l.px[(size_t(jy) * size_t(l.w) + size_t(jx)) * 4];
            const auto mix = [&](int i) { return (double(q00[i]) * (1 - tx) + double(q10[i]) * tx) * (1 - ty) + (double(q01[i]) * (1 - tx) + double(q11[i]) * tx) * ty; };
            const double f = edge * p.opacity, cover = mix(3) * f;
            if (cover <= 0) continue;
            uint8_t* o = &im.rgb[(size_t(y) * size_t(im.width) + size_t(x)) * 3];
            for (int i = 0; i < 3; ++i) o[i] = uint8_t(std::clamp(o[i] * (1 - cover) + mix(i) * f + 0.5, 0.0, 255.0));
        }
}
void draw(art::PdfCanvas& out, const Picture& p, const Asset& a) {
    if (p.opacity <= 0) return;
    const art::Bitmap& b = a.image;
    const auto [s, c] = art::det::sincos(art::rad(p.angle));
    const double cx = p.box.x + p.box.w / 2, cy = p.box.y + p.box.h / 2, m = p.flip ? -1 : 1;
    out.save();
    if (p.opacity < 1) out.opacity(p.opacity);
    out.transform(m * c, -m * s, s, c, cx, cy);  // origen en el centro de la imagen
    if (b.jpegChannels) out.jpeg(a.bytes, b.width, b.height, b.jpegChannels, -p.box.w / 2, -p.box.h / 2, p.box.w, p.box.h);
    else {
        art::Image rgb;
        rgb.width = b.width; rgb.height = b.height;
        rgb.rgb.resize(size_t(b.width) * size_t(b.height) * 3);
        std::vector<uint8_t> alpha(b.alpha ? size_t(b.width) * size_t(b.height) : 0);
        for (size_t i = 0; i < b.rgba.size() / 4; ++i) {
            for (size_t q = 0; q < 3; ++q) rgb.rgb[i * 3 + q] = b.rgba[i * 4 + q];
            if (b.alpha) alpha[i] = b.rgba[i * 4 + 3];
        }
        if (b.alpha) spreadColor(rgb, alpha);
        out.image(rgb, -p.box.w / 2, -p.box.h / 2, p.box.w, p.box.h, std::move(alpha));
    }
    out.restore();
}
}  // namespace comic
