#include "artcore/mesh.hpp"
#include <algorithm>
namespace art {
namespace {
struct RingPoint { double r, z, nr, nz; };
void polygon(Mesh& m, std::initializer_list<Vec3> p) {
    const Vec3* v = p.begin();
    const Vec3 n = normalized(cross(v[1] - v[0], v[2] - v[0]));
    const uint32_t b = uint32_t(m.pos.size());
    for (const Vec3& q : p) { m.pos.push_back(q); m.nrm.push_back(n); }
    for (uint32_t i = 2; i < p.size(); ++i) m.idx.insert(m.idx.end(), {b, b + i - 1, b + i});
}
void revolve(Mesh& m, const std::vector<RingPoint>& prof, int seg) {
    const uint32_t b = uint32_t(m.pos.size()), w = uint32_t(seg) + 1;
    for (const RingPoint& p : prof)
        for (int j = 0; j <= seg; ++j) {
            const auto [s, c] = det::sincos(2 * kPi * double(j % seg) / seg);
            m.pos.push_back({p.r * c, p.r * s, p.z});
            m.nrm.push_back({p.nr * c, p.nr * s, p.nz});
        }
    for (uint32_t i = 0; i + 1 < prof.size(); ++i)
        for (uint32_t j = 0; j < uint32_t(seg); ++j) {
            const uint32_t a = b + i * w + j, d = a + w;
            if (prof[i].r > 0) m.idx.insert(m.idx.end(), {a, a + 1, d + 1});
            if (prof[i + 1].r > 0) m.idx.insert(m.idx.end(), {a, d + 1, d});
        }
}
// Panel con huecos: se corta en franjas horizontales por cada vértice; en cada
// franja las aristas no se cruzan y el interior son trapecios.
void slab(Mesh& m, const Contours& in, double sx, double t, double sz) {
    Contours c = in;
    const auto inside = [&](const Flat& p, size_t skip) {
        bool odd = false;
        for (size_t k = 0; k < c.size(); ++k) {
            if (k == skip) continue;
            for (size_t i = 0, j = c[k].size() - 1; i < c[k].size(); j = i++) {
                const Flat &a = c[k][i], &b = c[k][j];
                if ((a.z > p.z) != (b.z > p.z) && p.x < (b.x - a.x) * (p.z - a.z) / (b.z - a.z) + a.x) odd = !odd;
            }
        }
        return odd;
    };
    std::vector<double> levels;
    struct Edge { Flat lo, hi; };
    std::vector<Edge> edges;
    for (size_t k = 0; k < c.size(); ++k) {
        double area = 0;
        for (size_t i = 0, j = c[k].size() - 1; i < c[k].size(); j = i++) area += c[k][j].x * c[k][i].z - c[k][i].x * c[k][j].z;
        // Sentido antihorario visto desde -Y para lo macizo y horario para los huecos.
        if ((area > 0) == inside({(c[k][0].x + c[k][1].x) / 2, (c[k][0].z + c[k][1].z) / 2}, k)) std::reverse(c[k].begin(), c[k].end());
        for (size_t i = 0; i < c[k].size(); ++i) {
            const Flat a = c[k][i], b = c[k][(i + 1) % c[k].size()];
            levels.push_back(a.z);
            if (a.z != b.z) edges.push_back(a.z < b.z ? Edge{a, b} : Edge{b, a});
            if (a.x == b.x && a.z == b.z) continue;
            polygon(m, {{a.x * sx, 0, a.z * sz}, {a.x * sx, t, a.z * sz}, {b.x * sx, t, b.z * sz}, {b.x * sx, 0, b.z * sz}});
        }
    }
    std::sort(levels.begin(), levels.end());
    levels.erase(std::unique(levels.begin(), levels.end()), levels.end());
    const auto at = [](const Edge& e, double z) { return e.lo.x + (e.hi.x - e.lo.x) * ((z - e.lo.z) / (e.hi.z - e.lo.z)); };
    for (size_t k = 0; k + 1 < levels.size(); ++k) {
        const double z0 = levels[k], z1 = levels[k + 1];
        if (z1 - z0 < 1e-9) continue;
        struct Cut { double mid, x0, x1; };
        std::vector<Cut> cut;
        for (const Edge& e : edges) if (e.lo.z <= z0 && e.hi.z >= z1) { const double a = at(e, z0), b = at(e, z1); cut.push_back({a + b, a, b}); }
        std::sort(cut.begin(), cut.end(), [](const Cut& a, const Cut& b) { return a.mid < b.mid; });
        for (size_t i = 0; i + 1 < cut.size(); i += 2) {
            const Cut &a = cut[i], &b = cut[i + 1];
            for (const double y : {0.0, t}) {
                const uint32_t v = uint32_t(m.pos.size());
                for (const Vec3& p : {Vec3{a.x0 * sx, y, z0 * sz}, Vec3{b.x0 * sx, y, z0 * sz}, Vec3{b.x1 * sx, y, z1 * sz}, Vec3{a.x1 * sx, y, z1 * sz}}) { m.pos.push_back(p); m.nrm.push_back({0, y > 0 ? 1.0 : -1.0, 0}); }
                if (y > 0) m.idx.insert(m.idx.end(), {v, v + 2, v + 1, v, v + 3, v + 2});
                else m.idx.insert(m.idx.end(), {v, v + 1, v + 2, v, v + 2, v + 3});
            }
        }
    }
}
}  // namespace
Mesh buildMesh(const Shape& s) {
    Mesh m;
    const int seg = std::clamp(s.segments, 3, 256);
    const double a = s.dims.x, b = s.dims.y, c = s.dims.z, x = a / 2, y = b / 2;
    switch (s.type) {
        case ShapeType::None: break;
        case ShapeType::Box:
            polygon(m, {{-x, -y, 0}, {-x, y, 0}, {x, y, 0}, {x, -y, 0}});
            polygon(m, {{-x, -y, c}, {x, -y, c}, {x, y, c}, {-x, y, c}});
            polygon(m, {{-x, -y, 0}, {x, -y, 0}, {x, -y, c}, {-x, -y, c}});
            polygon(m, {{x, y, 0}, {-x, y, 0}, {-x, y, c}, {x, y, c}});
            polygon(m, {{x, -y, 0}, {x, y, 0}, {x, y, c}, {x, -y, c}});
            polygon(m, {{-x, y, 0}, {-x, -y, 0}, {-x, -y, c}, {-x, y, c}});
            break;
        case ShapeType::Prism:
            polygon(m, {{-x, -y, 0}, {-x, y, 0}, {x, y, 0}, {x, -y, 0}});
            polygon(m, {{-x, -y, 0}, {x, -y, 0}, {x, 0, c}, {-x, 0, c}});
            polygon(m, {{x, y, 0}, {-x, y, 0}, {-x, 0, c}, {x, 0, c}});
            polygon(m, {{x, -y, 0}, {x, y, 0}, {x, 0, c}});
            polygon(m, {{-x, y, 0}, {-x, -y, 0}, {-x, 0, c}});
            break;
        case ShapeType::Slab:
            if (s.outline) slab(m, *s.outline, a, b, c);
            break;
        case ShapeType::Sculpt:
            if (s.sculpt) {
                m = sculptMesh(*s.sculpt);
                if (a != 1 || b != 1 || c != 1) {
                    for (Vec3& v : m.pos) v = {v.x * a, v.y * b, v.z * c};
                    for (Vec3& v : m.nrm) v = normalized({v.x / a, v.y / b, v.z / c});
                }
            }
            break;
        case ShapeType::Hip: {
            const double rx = std::max(x - y, 0.0), ry = std::max(y - x, 0.0);
            polygon(m, {{-x, -y, 0}, {-x, y, 0}, {x, y, 0}, {x, -y, 0}});
            const Vec3 l{-rx, ry > 0 ? -ry : 0, c}, r{rx, ry > 0 ? -ry : 0, c}, l2{-rx, ry, c}, r2{rx, ry, c};
            if (rx > 0) polygon(m, {{-x, -y, 0}, {x, -y, 0}, r, l}); else polygon(m, {{-x, -y, 0}, {x, -y, 0}, l});
            if (rx > 0) polygon(m, {{x, y, 0}, {-x, y, 0}, l2, r2}); else polygon(m, {{x, y, 0}, {-x, y, 0}, l2});
            if (ry > 0) polygon(m, {{x, -y, 0}, {x, y, 0}, l2, l}); else polygon(m, {{x, -y, 0}, {x, y, 0}, r});
            if (ry > 0) polygon(m, {{-x, y, 0}, {-x, -y, 0}, l, l2}); else polygon(m, {{-x, y, 0}, {-x, -y, 0}, l});
            break;
        }
        case ShapeType::Plane:
            polygon(m, {{-x, -y, 0}, {x, -y, 0}, {x, y, 0}, {-x, y, 0}});
            m.closed = false;
            break;
        case ShapeType::Sphere: {
            const int n = std::max(2, seg / 2);
            std::vector<RingPoint> p;
            for (int i = 0; i <= n; ++i) {
                const auto [sn, cs] = det::sincos(kPi * (double(i) / n - 0.5));
                const double r = (i == 0 || i == n) ? 0.0 : cs;
                p.push_back({r, sn, r, sn});
            }
            revolve(m, p, seg);
            for (Vec3& v : m.pos) v = {v.x * a, v.y * b, v.z * c};
            for (Vec3& v : m.nrm) v = normalized({v.x / a, v.y / b, v.z / c});
            break;
        }
        case ShapeType::Cylinder: {
            const Vec3 n = normalized({c, 0, a - b});
            revolve(m, {{a, 0, n.x, n.z}, {b, c, n.x, n.z}}, seg);
            if (a > 0) revolve(m, {{0, 0, 0, -1}, {a, 0, 0, -1}}, seg);
            if (b > 0) revolve(m, {{b, c, 0, 1}, {0, c, 0, 1}}, seg);
            break;
        }
        case ShapeType::Ball: {
            // Esfera que choca con el plano z = 0: casquete plano, borde redondeado
            // y ensanche lateral para que el volumen no cambie.
            const double q = std::clamp(b, 0.0, 0.8), tall = 1 - 0.35 * q + 0.35 * std::clamp(c, 0.0, 1.0);
            const double wide = 1 / std::sqrt(tall) + 0.10 * q, floor = -tall * (1 - 0.75 * q);
            const int n = std::max(8, seg / 2);
            std::vector<RingPoint> p;
            std::vector<std::pair<double, double>> v;
            for (int i = 0; i <= n; ++i) {
                const auto [sn, cs] = det::sincos(kPi * (double(i) / n - 0.5));
                const double r = i == 0 || i == n ? 0.0 : cs, z = sn * tall, k = 0.22 * q;
                const double t = k > 0 ? std::max(k - std::fabs(z - floor), 0.0) / k : 0;  // máximo suave: borde redondeado
                v.push_back({r * a * wide, (std::max(z, floor) + t * t * k * 0.25) * a});
            }
            for (size_t i = 0; i < v.size(); ++i) {
                const auto& e = v[i ? i - 1 : 0]; const auto& f = v[std::min(i + 1, v.size() - 1)];
                Vec3 t = normalized({f.first - e.first, 0, f.second - e.second});
                if (i == 0) t = {1, 0, 0};
                if (i + 1 == v.size()) t = {-1, 0, 0};
                p.push_back({v[i].first, v[i].second - v[0].second, t.z, -t.x});
            }
            revolve(m, p, seg);
            break;
        }
        case ShapeType::Blade: {
            constexpr int U = 10, V = 16;
            const auto at = [&](int i, int j, double side) {
                const double q = double(i) / U, v = 2.0 * j / V - 1, h = a / 2 * (0.30 + 0.70 * q * q);
                const double rim = 1 - v * v * v * v * v * v * v * v;
                return Vec3{side * c / 2 * (1 - q * q) * rim, b * q * (1 - 0.22 * v * v * q), h * v};
            };
            for (const double side : {1.0, -1.0})
                for (int i = 0; i < U; ++i)
                    for (int j = 0; j < V; ++j) {
                        const Vec3 p[4] = {at(i, j, side), at(i + 1, j, side), at(i + 1, j + 1, side), at(i, j + 1, side)};
                        const Vec3 n = normalized(cross(p[2] - p[0], p[3] - p[1]) * side);
                        const uint32_t k = uint32_t(m.pos.size());
                        for (const Vec3& q : p) { m.pos.push_back(q); m.nrm.push_back(n); }
                        if (side > 0) m.idx.insert(m.idx.end(), {k, k + 1, k + 2, k, k + 2, k + 3});
                        else m.idx.insert(m.idx.end(), {k, k + 2, k + 1, k, k + 3, k + 2});
                    }
            break;
        }
        case ShapeType::Torus: {
            const int n = std::max(8, seg / 2);
            std::vector<RingPoint> p;
            for (int i = 0; i <= n; ++i) {
                const auto [sn, cs] = det::sincos(2 * kPi * double(i % n) / n);
                p.push_back({a + b * cs, b * sn, cs, sn});
            }
            revolve(m, p, seg);
            break;
        }
        case ShapeType::Arc: {
            const int n = std::max(6, seg);
            const double sweep = rad(std::clamp(c, 1.0, 360.0));
            for (int i = 0; i <= n; ++i) {
                const double t = double(i) / n;
                const auto [sn, cs] = det::sincos(sweep * (t - 0.5));
                const double w = b * det::sin(kPi * std::min(1.0, t * 0.55 + (t > 0.85 ? (t - 0.85) * 3 : 0)));  // ancha al final, como un golpe
                for (const double r : {a - w, a}) { m.pos.push_back({r * cs, r * sn, 0}); m.nrm.push_back({0, 0, 1}); }
                if (i) { const uint32_t k = uint32_t(i) * 2; m.idx.insert(m.idx.end(), {k - 2, k - 1, k + 1, k - 2, k + 1, k}); }
            }
            m.closed = false;
            break;
        }
        case ShapeType::Capsule: {
            // Dos esferas unidas por el cono tangente a ambas.
            const double sn = std::clamp((a - b) / c, -0.99, 0.99);
            const double phi = det::atan2(sn, std::sqrt(1 - sn * sn));
            const int n = std::max(3, seg / 4);
            std::vector<RingPoint> p;
            const auto arc = [&](double r, double z, double f0, double f1) {
                for (int i = 0; i <= n; ++i) {
                    const auto [s1, c1] = det::sincos(f0 + (f1 - f0) * i / n);
                    const bool pole = (f0 < -1.57 && i == 0) || (f1 > 1.57 && i == n);
                    const double k = pole ? 0.0 : c1;
                    p.push_back({r * k, z + r * s1, k, s1});
                }
            };
            arc(a, 0, -kPi / 2, phi);
            arc(b, c, phi, kPi / 2);
            revolve(m, p, seg);
            break;
        }
    }
    return m;
}
}  // namespace art
