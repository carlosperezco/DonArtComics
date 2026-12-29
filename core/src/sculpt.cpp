// Formas orgánicas: unión suave de piezas, con rugosidad, y terrenos.
#include <deque>
#include <mutex>
#include <stdexcept>
#include "artcore/mesh.hpp"
#include "field.hpp"
namespace art {
namespace {
double sat(double v) { return std::clamp(v, 0.0, 1.0); }
double fbm(const Vec3& p, int octaves) {
    double sum = 0, amp = 0.5, f = 1;
    for (int i = 0; i < octaves; ++i) { sum += amp * noise3(p * f + Vec3{i * 17.3, i * 9.1, i * 5.7}); amp *= 0.5; f *= 2.03; }
    return sum;
}
struct RoughView {
    using Near = std::vector<uint32_t>;
    const Field& f;
    double amp, grain;
    Vec3 off;
    double bump(const Vec3& p) const { return amp > 0 ? amp * (noise3(p * grain + off) + 0.6 * noise3(p * (grain * 2.3) + off) + 0.45 * noise3(p * (grain * 5.1) + off)) : 0; }
    double at(const Vec3& p) const { return f.eval(p) - bump(p); }
    double at(const Vec3& p, const Near& n) const { return f.eval(p, &n) - bump(p); }
    void nearby(const Vec3& c, double r, Near& n) const { f.nearby(c, r + amp * 2.1, n); }
};
// Alturas en metros sobre una planta de lado 2 (u, v en -1..1).
double height(const Sculpt& s, double u, double v) {
    const double r = std::sqrt(u * u + v * v), k = 2.2;
    const Vec3 p{u * k, v * k, s.seed * 3.71 + 0.5};
    const auto ridge = [&](double f) { double sum = 0, amp = 0.55, w = 1; for (int i = 0; i < 5; ++i) { const double n = 1 - std::fabs(noise3(p * f + Vec3{0, 0, i * 7.0})); sum += amp * n * n * w; w = sat(n * n * 1.6); amp *= 0.5; f *= 2.1; } return sum; };
    const double fall = sat(1 - r), dome = fall * fall * (3 - 2 * fall), rough = std::clamp(s.rough, 0.0, 1.0);
    double h = 0;
    switch (s.relief) {
        case 1: h = dome * (1 + 0.5 * rough * fbm(p * 1.4, 4)); break;                                              // colina
        case 2: { const double e = sat((fall + 0.10 * rough * fbm(p * 2.5, 4)) * 2.6 - 0.35); h = e * e * (3 - 2 * e) * (0.94 + 0.10 * rough * fbm(p * 3, 4)); break; }   // meseta
        case 3: { const double e = fall, cone = e * e * 0.55 + e * 0.45, pit = sat(1 - r / 0.16); h = (cone * (1 + 0.10 * rough * fbm(p * 4, 4)) - pit * 0.24) ; break; }                     // volcán
        case 4: { const double y = sat(1 - std::fabs(v) * 1.05), x = sat((1 - std::fabs(u)) * 3), m = y * y * (3 - 2 * y) * x; h = m * (0.30 + (0.35 + 0.65 * rough) * ridge(1.2)); break; }  // sierra
        default: h = (0.30 * dome + 0.70 * fall) * (0.30 + (0.35 + 0.65 * rough) * ridge(0.9)); break;              // picos
    }
    return std::max(h, 0.0);
}
Mesh terrain(const Sculpt& s) {
    Mesh m;
    const int nx = std::clamp(int(s.land.x / s.cell), 8, 320), ny = std::clamp(int(s.land.y / s.cell), 8, 320);
    std::vector<double> z(size_t(nx + 1) * size_t(ny + 1));
    const auto at = [&](int i, int j) -> double& { return z[size_t(std::clamp(j, 0, ny)) * size_t(nx + 1) + size_t(std::clamp(i, 0, nx))]; };
    double top = 1e-9;
    for (int j = 0; j <= ny; ++j) for (int i = 0; i <= nx; ++i) top = std::max(top, at(i, j) = height(s, 2.0 * i / nx - 1, 2.0 * j / ny - 1));
    const double dx = s.land.x / nx, dy = s.land.y / ny;
    for (double& q : z) q *= s.land.z / top;
    for (int j = 0; j <= ny; ++j) for (int i = 0; i <= nx; ++i) {
        m.pos.push_back({(i - nx / 2.0) * dx, (j - ny / 2.0) * dy, at(i, j)});
        m.nrm.push_back(normalized({(at(i - 1, j) - at(i + 1, j)) / (2 * dx), (at(i, j - 1) - at(i, j + 1)) / (2 * dy), 1}));
    }
    for (int j = 0; j < ny; ++j) for (int i = 0; i < nx; ++i) {
        const uint32_t a = uint32_t(j) * uint32_t(nx + 1) + uint32_t(i), b = a + 1, c = a + uint32_t(nx) + 1, d = c + 1;
        if (at(i, j) <= 0 && at(i + 1, j) <= 0 && at(i, j + 1) <= 0 && at(i + 1, j + 1) <= 0) continue;
        if (std::fabs(at(i, j) - at(i + 1, j + 1)) <= std::fabs(at(i + 1, j) - at(i, j + 1))) m.idx.insert(m.idx.end(), {a, b, d, a, d, c});
        else m.idx.insert(m.idx.end(), {a, b, c, b, d, c});
    }
    return m;
}
Mesh carve(const Sculpt& s) {
    Field f;
    Vec3 lo{1e9, 1e9, 1e9}, hi{-1e9, -1e9, -1e9};
    const auto grow = [&](const Vec3& p, double r) { lo = {std::min(lo.x, p.x - r), std::min(lo.y, p.y - r), std::min(lo.z, p.z - r)}; hi = {std::max(hi.x, p.x + r), std::max(hi.y, p.y + r), std::max(hi.z, p.z + r)}; };
    for (const SculptPart& q : s.parts)
        for (int k = 0; k < (q.both ? 2 : 1); ++k) {
            const double sx = k ? -1 : 1;
            const Vec3 at{q.pos.x * sx, q.pos.y, q.pos.z}, to{q.to.x * sx, q.to.y, q.to.z};
            const Mat4 m = Pose{Quat::euler(rad(q.euler.x), rad(q.euler.y) * sx, rad(q.euler.z) * sx), at}.matrix();
            Prim p = q.kind == 1 ? Prim::cone(at, to, q.dims.x, q.dims.y, q.soft, 0, q.step == 1)
                   : q.kind == 3 ? Prim::profile(m, q.dims.x, q.path, q.round, q.soft, 0, q.step == 1)
                   : q.kind == 2 ? Prim::box(m, q.dims, q.round * std::min({q.dims.x, q.dims.y, q.dims.z}), q.soft, 0, q.step == 1) : Prim::ellipsoid(m, q.dims, q.soft, 0, q.step == 1);
            p.late = q.step == 2;
            f.add(p);
            if (q.step == 1) continue;
            const double pad = q.soft * 0.5 + s.rough * 2.1 + 2 * s.cell;
            if (q.kind == 1) { grow(at, q.dims.x + pad); grow(to, q.dims.y + pad); }
            else if (q.kind == 3) { for (const Vec3& v : *q.path) for (const double e : {-q.dims.x, q.dims.x}) grow(m.point({e, v.y, v.z}), pad); }
            else for (int c = 0; c < 8; ++c) grow(m.point({c & 1 ? q.dims.x : -q.dims.x, c & 2 ? q.dims.y : -q.dims.y, c & 4 ? q.dims.z : -q.dims.z}), pad);
        }
    f.finish();
    Mesh m;
    if (hi.x < lo.x) return m;
    const Vec3 d = hi - lo;
    // Un detalle demasiado fino para el tamaño se limita: unas 6 millones de celdas.
    const double cell = std::max(s.cell, std::cbrt(d.x * d.y * d.z / 6e6));
    netSurface(RoughView{f, s.rough, s.grain, Vec3{s.seed * 7.13, s.seed * 3.7, s.seed * 1.9}}, Chunk{Mat4{}, lo, hi, cell}, nullptr, m.pos, m.nrm, m.idx);
    for (Vec3& n : m.nrm) if (dot(n, n) < 0.5) n = {0, 0, 1};       // pieza más fina que la malla
    return m;
}
}  // namespace
Mesh sculptMesh(const Sculpt& s) {
    // Varios elementos iguales de una escena comparten la malla ya calculada.
    static std::mutex lock;
    static std::deque<std::pair<std::string, std::shared_ptr<const Mesh>>> memory;
    {
        const std::lock_guard<std::mutex> hold(lock);
        for (const auto& m : memory) if (m.first == s.key) return *m.second;
    }
    auto made = std::make_shared<const Mesh>(s.land.x > 0 ? terrain(s) : carve(s));
    const std::lock_guard<std::mutex> hold(lock);
    memory.push_back({s.key, made});
    if (memory.size() > 160) memory.pop_front();
    return *made;
}
}  // namespace art
