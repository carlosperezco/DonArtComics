// Campos de distancia y extracción de su superficie. Uso interno del núcleo.
#pragma once
#include <algorithm>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>
#include "artcore/math.hpp"
#include "parallel.hpp"
namespace art {
double noise3(const Vec3& p);                       // ruido suave en [-1, 1]
struct Prim {
    enum class Kind : uint8_t { Ellipsoid, Cone, Box, Profile } kind = Kind::Ellipsoid;
    Mat4 inv;                                       // al sistema de la pieza (elipsoide, caja)
    Vec3 dims, a, ba;                               // radios o semilados | origen y vector del cono
    double r1 = 0, r2 = 0, l2 = 0, il2 = 0, a2 = 0, rr = 0;
    double soft = 0.01;                             // radio de la unión
    double round = 0;
    int bone = 0;
    bool cut = false;
    bool late = false;                              // se suma después de los recortes (flequillos)
    std::shared_ptr<const std::vector<Vec3>> outline;   // Profile: contorno (0, y, z) extendido a lo largo de X
    uint8_t use = 0;                                // 0 siempre, 1 solo la piel, 2 solo la ropa
    static Prim ellipsoid(const Mat4& m, const Vec3& r, double soft, int bone, bool cut);
    static Prim box(const Mat4& m, const Vec3& half, double round, double soft, int bone, bool cut);
    static Prim cone(const Vec3& a, const Vec3& b, double ra, double rb, double soft, int bone, bool cut);
    static Prim profile(const Mat4& m, double half, std::shared_ptr<const std::vector<Vec3>> outline, double round, double soft, int bone, bool cut);
    double dist(const Vec3& p) const;
};
class Field {
public:
    void add(const Prim& p) { prims_.push_back(p); }
    void finish();                                  // las que restan van al final
    bool empty() const { return prims_.empty(); }
    const std::vector<Prim>& prims() const { return prims_; }
    // subset: índices a considerar o nullptr; bone: hueso de la pieza más cercana.
    double eval(const Vec3& p, const std::vector<uint32_t>* subset = nullptr, int* bone = nullptr) const { return over(1e9, p, subset, bone); }
    double over(double d, const Vec3& p, const std::vector<uint32_t>* subset, int* bone = nullptr) const;
    void nearby(const Vec3& c, double r, std::vector<uint32_t>& out) const;
    void perBone(const Vec3& p, std::vector<double>& best) const;
private:
    std::vector<Prim> prims_;
};
struct Chunk {
    Mat4 frame;
    Vec3 lo, hi;                                    // en su propio sistema
    double cell;
    bool contains(const Vec3& world, double inset) const {
        const Vec3 p = frame.rigidInverse().point(world);
        return p.x > lo.x + inset && p.x < hi.x - inset && p.y > lo.y + inset && p.y < hi.y - inset && p.z > lo.z + inset && p.z < hi.z - inset;
    }
};
struct FieldView {
    using Near = std::vector<uint32_t>;
    const Field& f;
    explicit FieldView(const Field& x) : f(x) {}
    double at(const Vec3& p) const { return f.eval(p); }
    double at(const Vec3& p, const Near& n) const { return f.eval(p, &n); }
    void nearby(const Vec3& c, double r, Near& n) const { f.nearby(c, r, n); }
};
// Malla de la superficie d = 0 dentro del bloque ("surface nets"): un vértice por
// celda atravesada, ajustado después a la superficie. skip descarta celdas.
template <class View>
void netSurface(const View& f, const Chunk& c, const std::function<bool(const Vec3&)>& skip, std::vector<Vec3>& pos, std::vector<Vec3>& nrm, std::vector<uint32_t>& idx) {
    constexpr int B = 8;
    const double h = c.cell;
    const Vec3 size = c.hi - c.lo;
    const auto blocks = [&](double v) { return std::max(1, int(std::ceil(v / (h * B)))); };
    const int bx = blocks(size.x), by = blocks(size.y), bz = blocks(size.z);
    const int nx = bx * B, ny = by * B, nz = bz * B;
    const double radius = h * (B / 2.0 + 1) * 1.7320508075688772;
    const auto cellId = [&](int x, int y, int z) { return (size_t(z) * size_t(ny) + size_t(y)) * size_t(nx) + size_t(x); };
    std::vector<uint32_t> vertex(size_t(nx) * size_t(ny) * size_t(nz), UINT32_MAX);
    struct Edge { int x, y, z, axis; bool flip; };
    // Por rebanadas, a la vez; luego se juntan en orden, así que el resultado no depende de los hilos.
    struct Slice { std::vector<Vec3> pos, nrm; std::vector<size_t> cell; std::vector<Edge> edges; };
    std::vector<Slice> slices(static_cast<size_t>(bz));
    const auto corner = [&](int x, int y, int z) { return c.frame.point({c.lo.x + x * h, c.lo.y + y * h, c.lo.z + z * h}); };
    parallel(slices.size(), [&](size_t slice) {
    const int kz = int(slice);
    Slice& out = slices[slice];
    typename View::Near nearby;
    std::vector<double> v(size_t(B + 1) * (B + 1) * (B + 1));
    for (int ky = 0; ky < by; ++ky) for (int kx = 0; kx < bx; ++kx) {
        const Vec3 mid = c.frame.point({c.lo.x + (kx + 0.5) * B * h, c.lo.y + (ky + 0.5) * B * h, c.lo.z + (kz + 0.5) * B * h});
        f.nearby(mid, radius, nearby);
        if (std::fabs(f.at(mid, nearby)) > radius * 1.6) continue;
        const auto val = [&](int x, int y, int z) -> double& { return v[(size_t(z) * (B + 1) + size_t(y)) * (B + 1) + size_t(x)]; };
        for (int z = 0; z <= B; ++z) for (int y = 0; y <= B; ++y) for (int x = 0; x <= B; ++x) val(x, y, z) = f.at(corner(kx * B + x, ky * B + y, kz * B + z), nearby);
        for (int z = 0; z < B; ++z) for (int y = 0; y < B; ++y) for (int x = 0; x < B; ++x) {
            double d[8];
            int in = 0;
            for (int i = 0; i < 8; ++i) { d[i] = val(x + (i & 1), y + ((i >> 1) & 1), z + (i >> 2)); in += d[i] < 0; }
            if (in == 0 || in == 8) continue;
            const int X = kx * B + x, Y = ky * B + y, Z = kz * B + z;
            Vec3 sum;
            int n = 0;
            static const int e[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3}, {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
            for (const auto& q : e) {
                if ((d[q[0]] < 0) == (d[q[1]] < 0)) continue;
                const double t = d[q[0]] / (d[q[0]] - d[q[1]]);
                const auto P = [](int i) { return Vec3{double(i & 1), double((i >> 1) & 1), double(i >> 2)}; };
                sum = sum + P(q[0]) + (P(q[1]) - P(q[0])) * t;
                ++n;
            }
            sum = sum * (1.0 / n);
            Vec3 p = c.frame.point({c.lo.x + (X + sum.x) * h, c.lo.y + (Y + sum.y) * h, c.lo.z + (Z + sum.z) * h});
            if (skip && skip(p)) continue;
            Vec3 g;
            for (int pass = 0; pass < 2; ++pass) {
                const double s = h * 0.35;
                g = {f.at({p.x + s, p.y, p.z}, nearby) - f.at({p.x - s, p.y, p.z}, nearby), f.at({p.x, p.y + s, p.z}, nearby) - f.at({p.x, p.y - s, p.z}, nearby),
                     f.at({p.x, p.y, p.z + s}, nearby) - f.at({p.x, p.y, p.z - s}, nearby)};
                const double l = length(g);
                if (l < 1e-12) break;
                g = g * (1 / l);
                if (pass == 0) p = p - g * std::clamp(f.at(p, nearby) / std::max(l / (2 * s), 0.3), -h * 0.5, h * 0.5);
            }
            out.cell.push_back(cellId(X, Y, Z));
            out.pos.push_back(p);
            out.nrm.push_back(normalized(g));
            const bool s0 = d[0] < 0;
            if (s0 != (d[1] < 0)) out.edges.push_back({X, Y, Z, 0, s0});
            if (s0 != (d[2] < 0)) out.edges.push_back({X, Y, Z, 1, s0});
            if (s0 != (d[4] < 0)) out.edges.push_back({X, Y, Z, 2, s0});
        }
    }
    });
    std::vector<Edge> edges;
    for (const Slice& q : slices) {
        for (size_t i = 0; i < q.cell.size(); ++i) vertex[q.cell[i]] = uint32_t(pos.size() + i);
        pos.insert(pos.end(), q.pos.begin(), q.pos.end());
        nrm.insert(nrm.end(), q.nrm.begin(), q.nrm.end());
        edges.insert(edges.end(), q.edges.begin(), q.edges.end());
    }
    for (const Edge& e : edges) {
        const int u = (e.axis + 1) % 3, w = (e.axis + 2) % 3;
        int at[3] = {e.x, e.y, e.z};
        if (at[u] == 0 || at[w] == 0) continue;
        uint32_t q[4];
        for (int i = 0; i < 4; ++i) {
            int s[3] = {at[0], at[1], at[2]};
            s[u] -= i == 1 || i == 2;
            s[w] -= i >= 2;
            q[i] = vertex[cellId(s[0], s[1], s[2])];
        }
        if (q[0] == UINT32_MAX || q[1] == UINT32_MAX || q[2] == UINT32_MAX || q[3] == UINT32_MAX) continue;
        if (!e.flip) std::swap(q[1], q[3]);
        // Se parte por la diagonal más corta.
        if (length(pos[q[0]] - pos[q[2]]) <= length(pos[q[1]] - pos[q[3]])) idx.insert(idx.end(), {q[0], q[1], q[2], q[0], q[2], q[3]});
        else idx.insert(idx.end(), {q[0], q[1], q[3], q[1], q[2], q[3]});
    }
}
}  // namespace art
