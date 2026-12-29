#include "brush.hpp"
namespace art {
void Canvas::put(size_t i, Color k, double a) {
    if (!smooth) { if (a < 0.5) return; a = 1; }
    uint8_t* p = &rgb[i * 3];
    const auto to = [&](uint8_t from, uint8_t v) { return uint8_t(from + (v - from) * a + 0.5); };
    p[0] = to(p[0], k.r); p[1] = to(p[1], k.g); p[2] = to(p[2], k.b);
    if (sky) (*sky)[i] = 0;
}
void Canvas::fill(const std::vector<Path2>& shapes, Color k, double alpha, const Clip2& clip) {
    double top = 1e9, low = -1e9;
    for (const Path2& p : shapes) for (const Pt& q : p) { top = std::min(top, q.y); low = std::max(low, q.y); }
    if (!(low > top)) return;
    const int y0 = int(std::max(0.0, std::floor(top))), y1 = int(std::min(h - 1.0, std::ceil(low)));
    cover_.assign(size_t(w) + 2, 0.f);
    constexpr int kRows = 5;
    std::vector<std::pair<double, int>> cross;
    for (int y = y0; y <= y1; ++y) {
        double lo = 1e9, hi = -1e9;
        for (int s = 0; s < kRows; ++s) {
            const double yy = y + (s + 0.5) / kRows;
            cross.clear();
            for (const Path2& p : shapes)
                for (size_t i = 0, n = p.size(); i < n; ++i) {
                    const Pt &a = p[i], &b = p[(i + 1) % n];
                    if ((a.y <= yy) != (b.y <= yy)) cross.push_back({a.x + (b.x - a.x) * (yy - a.y) / (b.y - a.y), b.y > a.y ? 1 : -1});
                }
            std::sort(cross.begin(), cross.end());
            int wind = 0;
            for (size_t i = 0; i + 1 < cross.size(); ++i) {
                wind += cross[i].second;
                if (!wind) continue;
                const double a = std::clamp(cross[i].first, 0.0, double(w)), b = std::clamp(cross[i + 1].first, 0.0, double(w));
                if (b <= a) continue;
                lo = std::min(lo, a); hi = std::max(hi, b);
                const int ia = int(a), ib = int(b);
                if (ia == ib) { cover_[size_t(ia)] += float(b - a); continue; }
                cover_[size_t(ia)] += float(ia + 1 - a);
                for (int x = ia + 1; x < ib; ++x) cover_[size_t(x)] += 1.f;
                cover_[size_t(ib)] += float(b - ib);
            }
        }
        if (hi < lo) continue;
        for (int x = int(lo); x <= std::min(w - 1, int(hi)); ++x) {
            const double v = std::min(1.0, double(cover_[size_t(x)]) / kRows);
            if (v > 0 && (!clip || clip(x, y))) put(size_t(y) * size_t(w) + size_t(x), k, smooth ? v * alpha : alpha < 0.45 ? 0 : v);
        }
        std::fill(cover_.begin() + int(lo), cover_.begin() + std::min(w + 2, int(hi) + 2), 0.f);
    }
}
void Canvas::stroke(const Path2& p, const std::vector<double>& width, Color k, double alpha, const Clip2& clip) {
    const size_t n = p.size();
    if (n < 2) return;
    Path2 left, right;
    for (size_t i = 0; i < n; ++i) {
        const Pt d = unit(p[std::min(i + 1, n - 1)] - p[i ? i - 1 : 0]), m{-d.y, d.x};
        const double half = std::max(width[i], 0.0) / 2;
        left.push_back(p[i] + m * half);
        right.push_back(p[i] - m * half);
    }
    // Remate redondo: media vuelta desde un borde hasta el otro.
    const auto cap = [&](Pt c, Pt d, double r, Path2& out) {
        if (r < 0.6) return;
        const Pt m{-d.y, d.x};
        static const double s[] = {0.3826834323650898, 0.7071067811865476, 0.9238795325112867, 1, 0.9238795325112867, 0.7071067811865476, 0.3826834323650898};
        static const double t[] = {0.9238795325112867, 0.7071067811865476, 0.3826834323650898, 0, -0.3826834323650898, -0.7071067811865476, -0.9238795325112867};
        for (int i = 0; i < 7; ++i) out.push_back(c + m * (r * t[i]) + d * (r * s[i]));
    };
    Path2 edge = left;
    cap(p[n - 1], unit(p[n - 1] - p[n - 2]), width[n - 1] / 2, edge);
    edge.insert(edge.end(), right.rbegin(), right.rend());
    cap(p[0], unit(p[0] - p[1]), width[0] / 2, edge);
    fill({edge}, k, alpha, clip);
}
Path2 curveThrough(const Path2& p, int steps) {
    Path2 out;
    if (p.empty()) return out;
    for (size_t i = 0; i + 1 < p.size(); ++i) {
        const Pt a = p[i ? i - 1 : 0], b = p[i], c = p[i + 1], d = p[std::min(i + 2, p.size() - 1)];
        for (int k = 0; k < steps; ++k) {
            const double t = double(k) / steps, t2 = t * t, t3 = t2 * t;
            out.push_back((b * 2 + (c - a) * t + (a * 2 - b * 5 + c * 4 - d) * t2 + (b * 3 - a - c * 3 + d) * t3) * 0.5);
        }
    }
    out.push_back(p.back());
    return out;
}
std::vector<double> taper(size_t n, double width, double in, double out) {
    std::vector<double> w(n);
    for (size_t i = 0; i < n; ++i) {
        const double t = double(i) / double(std::max<size_t>(n - 1, 1));
        w[i] = width * pow34(std::min({1.0, in > 0 ? t / in : 1.0, out > 0 ? (1 - t) / out : 1.0}));
    }
    return w;
}
}  // namespace art
