#include "artcore/vectorize.hpp"
#include <algorithm>
#include <cmath>
#include <unordered_map>
namespace art {
namespace {
constexpr uint16_t kSkip = 0xFFFF;
double norm(double x, double y) { return std::sqrt(x * x + y * y); }  // std::hypot varía entre sistemas
double length(Point a, Point b) { return norm(b.x - a.x, b.y - a.y); }
double offLine(Point p, Point a, Point b) {
    const double dx = b.x - a.x, dy = b.y - a.y, l2 = dx * dx + dy * dy;
    const double t = l2 > 0 ? std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / l2, 0.0, 1.0) : 0;
    return length(p, {a.x + dx * t, a.y + dy * t});
}
// Douglas-Peucker sobre una curva cerrada, sin recursión.
std::vector<Point> simplify(const std::vector<Point>& p, double eps) {
    const size_t n = p.size();
    // Dos puntos de partida estables: uno extremo y el más lejano a él.
    size_t a = 0, b = 0;
    for (size_t i = 1; i < n; ++i) if (p[i].x + p[i].y < p[a].x + p[a].y || (p[i].x + p[i].y == p[a].x + p[a].y && p[i].x < p[a].x)) a = i;
    double away = -1;
    for (size_t i = 0; i < n; ++i) if (const double d = length(p[i], p[a]); d > away) { away = d; b = i; }
    std::vector<char> keep(n, 0);
    keep[a] = keep[b] = 1;
    std::vector<std::pair<size_t, size_t>> todo{{a, b}, {b, a}};
    while (!todo.empty()) {
        const auto [s, e] = todo.back();
        todo.pop_back();
        const size_t count = (e + n - s) % n;
        double worst = eps;
        size_t at = n;
        for (size_t k = 1; k < count; ++k) {
            const size_t i = (s + k) % n;
            if (const double d = offLine(p[i], p[s], p[e]); d > worst) { worst = d; at = i; }
        }
        if (at == n) continue;
        keep[at] = 1;
        todo.push_back({s, at});
        todo.push_back({at, e});
    }
    std::vector<Point> out;
    for (size_t k = 0; k < n; ++k) if (keep[(a + k) % n]) out.push_back(p[(a + k) % n]);
    return out;
}
// Une los vértices con cúbicas de tangente continua, salvo en las esquinas.
CurvePath smooth(const std::vector<Point>& v, double eps) {
    const size_t n = v.size();
    struct Joint { bool corner; double x, y; };
    std::vector<Joint> j(n);
    for (size_t i = 0; i < n; ++i) {
        const Point a = v[(i + n - 1) % n], b = v[i], c = v[(i + 1) % n];
        const double la = length(a, b), lc = length(b, c);
        const double ux = (b.x - a.x) / la, uy = (b.y - a.y) / la, wx = (c.x - b.x) / lc, wy = (c.y - b.y) / lc;
        double tx, ty;
        // Una recta larga manda sobre el tramo corto: así no se abomba.
        if (la > 3 * lc && la > 12) { tx = ux; ty = uy; }
        else if (lc > 3 * la && lc > 12) { tx = wx; ty = wy; }
        else { tx = ux * lc + wx * la; ty = uy * lc + wy * la; }
        const double l = norm(tx, ty);
        const double turn = std::fabs(det::atan2(ux * wy - uy * wx, ux * wx + uy * wy));
        // Un arco suave simplificado cumple tramo * giro / 8 <= tolerancia. Si lo
        // supera con holgura, el punto es una esquina de verdad.
        const bool corner = n < 4 || l < 1e-9 || turn > 1.4 || std::min(la, lc) * turn / 8 > 2 * eps;
        j[i] = {corner, l > 0 ? tx / l : 0, l > 0 ? ty / l : 0};
    }
    CurvePath out;
    out.start = v[0];
    for (size_t i = 0; i < n; ++i) {
        const size_t k = (i + 1) % n;
        const Point a = v[i], b = v[k];
        const double l = length(a, b), h = l / 3, ux = (b.x - a.x) / l, uy = (b.y - a.y) / l;
        const Joint p = j[i].corner ? Joint{true, ux, uy} : j[i], q = j[k].corner ? Joint{true, ux, uy} : j[k];
        const bool straight = std::fabs(p.x * uy - p.y * ux) < 1e-6 && std::fabs(q.x * uy - q.y * ux) < 1e-6;
        out.segments.push_back({!straight, {a.x + p.x * h, a.y + p.y * h}, {b.x - q.x * h, b.y - q.y * h}, b});
    }
    return out;
}
}  // namespace

bool vectorize(const Image& im, const std::vector<uint8_t>* skip, double tolerance, size_t maxColors, std::vector<Region>& out) {
    const int w = im.width, h = im.height;
    const size_t total = size_t(w) * size_t(h);
    std::vector<uint16_t> label(total);
    std::unordered_map<uint32_t, uint16_t> ids;
    std::vector<size_t> area;
    out.clear();
    uint32_t last = UINT32_MAX;
    uint16_t lastId = 0;
    for (size_t i = 0; i < total; ++i) {
        if (skip && (*skip)[i]) { label[i] = kSkip; continue; }
        const uint8_t* p = &im.rgb[i * 3];
        const uint32_t c = uint32_t(p[0]) << 16 | uint32_t(p[1]) << 8 | p[2];
        if (c != last) {
            const auto [it, fresh] = ids.emplace(c, uint16_t(area.size()));
            if (fresh) {
                if (area.size() >= std::min<size_t>(maxColors, kSkip)) { out.clear(); return false; }
                area.push_back(0);
                out.push_back({{p[0], p[1], p[2]}, {}});
            }
            last = c;
            lastId = it->second;
        }
        label[i] = lastId;
        ++area[lastId];
    }
    // Se recorre el borde de cada región entre píxeles, con ella a la derecha.
    // Todo contorno tiene algún lado superior: basta con buscar desde ellos.
    std::vector<char> seen(total, 0);
    const auto at = [&](int x, int y) { return x < 0 || y < 0 || x >= w || y >= h ? kSkip : label[size_t(y) * size_t(w) + size_t(x)]; };
    static const int dx[4] = {1, 0, -1, 0}, dy[4] = {0, 1, 0, -1};           // E S O N
    static const int rx[4] = {0, -1, -1, 0}, ry[4] = {0, 0, -1, -1};         // píxel delante a la derecha
    static const int lx[4] = {0, 0, -1, -1}, ly[4] = {-1, 0, 0, -1};         // píxel delante a la izquierda
    std::vector<Point> line, exact;
    std::vector<std::pair<size_t, Point>> turns;  // posición en "line" y vértice
    for (int y0 = 0; y0 < h; ++y0)
        for (int x0 = 0; x0 < w; ++x0) {
            const size_t i0 = size_t(y0) * size_t(w) + size_t(x0);
            const uint16_t k = label[i0];
            if (k == kSkip || seen[i0] || at(x0, y0 - 1) == k) continue;
            line.clear();
            turns.clear();
            int x = x0, y = y0, d = 0;
            double twice = 0;
            do {
                if (d == 0) seen[size_t(y) * size_t(w) + size_t(x)] = 1;
                const int nx = x + dx[d], ny = y + dy[d];
                line.push_back({(x + nx) * 0.5, (y + ny) * 0.5});
                twice += double(x) * ny - double(nx) * y;
                x = nx; y = ny;
                const int before = d;
                if (at(x + rx[d], y + ry[d]) != k) d = (d + 1) & 3;
                else if (at(x + lx[d], y + ly[d]) == k) d = (d + 3) & 3;
                if (d != before) turns.push_back({line.size(), {double(x), double(y)}});
            } while (x != x0 || y != y0 || d != 0);
            if (std::fabs(twice) < 4) continue;  // motas de un píxel
            // Los puntos medios recortan las esquinas: entre dos lados rectos se
            // recupera el vértice.
            exact.clear();
            size_t from = 0;
            for (size_t i = 0; i < turns.size(); ++i) {
                const size_t m = turns.size(), n = line.size(), prev = turns[(i + m - 1) % m].first, here = turns[i].first, next = turns[(i + 1) % m].first;
                if ((here + n - prev) % n < 4 || (next + n - here) % n < 4) continue;
                exact.insert(exact.end(), line.begin() + long(from), line.begin() + long(here));
                exact.push_back(turns[i].second);
                from = here;
            }
            exact.insert(exact.end(), line.begin() + long(from), line.end());
            const std::vector<Point> v = simplify(exact, tolerance);
            if (v.size() >= 3) out[k].paths.push_back(smooth(v, tolerance));
        }
    std::vector<size_t> order(out.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return area[a] > area[b]; });
    std::vector<Region> sorted;
    for (const size_t i : order) sorted.push_back(std::move(out[i]));
    out = std::move(sorted);
    return true;
}
}  // namespace art
