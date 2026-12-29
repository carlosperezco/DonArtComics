#include "field.hpp"
namespace art {
double noise3(const Vec3& p) {
    const double fx = std::floor(p.x), fy = std::floor(p.y), fz = std::floor(p.z);
    const auto fade = [](double t) { return t * t * (3 - 2 * t); };
    const double u = fade(p.x - fx), v = fade(p.y - fy), w = fade(p.z - fz);
    const auto g = [&](int dx, int dy, int dz) {
        uint32_t h = uint32_t(int(fx) + dx) * 374761393u + uint32_t(int(fy) + dy) * 668265263u + uint32_t(int(fz) + dz) * 2147483647u;
        h = (h ^ (h >> 13)) * 1274126177u;
        return (h ^ (h >> 16)) / 2147483647.5 - 1.0;
    };
    const auto lerp = [](double a, double b, double t) { return a + (b - a) * t; };
    const double lo = lerp(lerp(g(0, 0, 0), g(1, 0, 0), u), lerp(g(0, 1, 0), g(1, 1, 0), u), v);
    return lerp(lo, lerp(lerp(g(0, 0, 1), g(1, 0, 1), u), lerp(g(0, 1, 1), g(1, 1, 1), u), v), w);
}
Prim Prim::ellipsoid(const Mat4& m, const Vec3& r, double soft, int bone, bool cut) {
    Prim p;
    p.inv = m.rigidInverse(); p.dims = r; p.soft = soft; p.bone = bone; p.cut = cut;
    return p;
}
Prim Prim::box(const Mat4& m, const Vec3& half, double round, double soft, int bone, bool cut) {
    Prim p = ellipsoid(m, half, soft, bone, cut);
    p.kind = Kind::Box; p.round = round;
    return p;
}
Prim Prim::cone(const Vec3& a, const Vec3& b, double ra, double rb, double soft, int bone, bool cut) {
    Prim p;
    p.kind = Kind::Cone;
    p.a = a; p.ba = b - a; p.r1 = ra; p.r2 = rb;
    p.l2 = dot(p.ba, p.ba); p.rr = ra - rb; p.a2 = p.l2 - p.rr * p.rr;
    // Si una esfera contiene a la otra, el cono tangente no existe.
    if (p.a2 <= 0) { p.rr = 0; p.r1 = p.r2 = std::max(ra, rb); p.a2 = std::max(p.l2, 1e-12); p.l2 = p.a2; }
    p.il2 = 1 / p.l2;
    p.soft = soft; p.bone = bone; p.cut = cut;
    return p;
}
Prim Prim::profile(const Mat4& m, double half, std::shared_ptr<const std::vector<Vec3>> outline, double round, double soft, int bone, bool cut) {
    Prim p = ellipsoid(m, {half, 1, 1}, soft, bone, cut);
    p.kind = Kind::Profile; p.round = round; p.outline = std::move(outline);
    return p;
}
double Prim::dist(const Vec3& w) const {
    switch (kind) {
        case Kind::Ellipsoid: {
            const Vec3 p = inv.point(w), q{p.x / dims.x, p.y / dims.y, p.z / dims.z}, s{q.x / dims.x, q.y / dims.y, q.z / dims.z};
            const double k0 = length(q), k1 = length(s);
            if (k1 < 1e-9) return -std::min({dims.x, dims.y, dims.z});
            return k0 * (k0 - 1) / k1;
        }
        case Kind::Box: {
            const Vec3 p = inv.point(w);
            const Vec3 q{std::fabs(p.x) - dims.x + round, std::fabs(p.y) - dims.y + round, std::fabs(p.z) - dims.z + round};
            return length({std::max(q.x, 0.0), std::max(q.y, 0.0), std::max(q.z, 0.0)}) + std::min(std::max({q.x, q.y, q.z}), 0.0) - round;
        }
        case Kind::Cone: {
            const Vec3 pa = w - a;
            const double y = dot(pa, ba), z = y - l2;
            const Vec3 t = pa * l2 - ba * y;
            const double x2 = dot(t, t), y2 = y * y * l2, z2 = z * z * l2;
            const double k = (rr > 0 ? 1.0 : rr < 0 ? -1.0 : 0.0) * rr * rr * x2;
            if ((z > 0 ? 1 : -1) * a2 * z2 > k) return std::sqrt(x2 + z2) * il2 - r2;
            if ((y > 0 ? 1 : -1) * a2 * y2 < k) return std::sqrt(x2 + y2) * il2 - r1;
            return (std::sqrt(x2 * a2 * il2) + y * rr) * il2 - r1;
        }
        case Kind::Profile: {
            const Vec3 p = inv.point(w);
            const std::vector<Vec3>& o = *outline;
            double d = 1e18, side = 1;
            for (size_t i = 0, j = o.size() - 1; i < o.size(); j = i++) {
                const double ey = o[j].y - o[i].y, ez = o[j].z - o[i].z, wy = p.y - o[i].y, wz = p.z - o[i].z;
                const double t = std::clamp((wy * ey + wz * ez) / std::max(ey * ey + ez * ez, 1e-18), 0.0, 1.0), by = wy - ey * t, bz = wz - ez * t;
                d = std::min(d, by * by + bz * bz);
                const bool up = p.z >= o[i].z, low = p.z < o[j].z, left = ey * wz > ez * wy;
                if ((up && low && left) || (!up && !low && !left)) side = -side;
            }
            const double qx = std::fabs(p.x) - dims.x + round, qy = side * std::sqrt(d) + round;
            const double ax = std::max(qx, 0.0), ay = std::max(qy, 0.0);
            return std::sqrt(ax * ax + ay * ay) + std::min(std::max(qx, qy), 0.0) - round;
        }
    }
    return 1e9;
}
void Field::finish() { std::stable_sort(prims_.begin(), prims_.end(), [](const Prim& a, const Prim& b) { return (a.late ? 2 : a.cut) < (b.late ? 2 : b.cut); }); }
double Field::over(double d, const Vec3& p, const std::vector<uint32_t>* subset, int* bone) const {
    double least = 1e9;
    const auto one = [&](const Prim& q) {
        const double e = q.dist(p), k = q.soft;
        if (q.cut) {  // resta suave
            const double t = std::max(k - std::fabs(d + e), 0.0) / k;
            d = std::max(d, -e) + t * t * k * 0.25;
            return;
        }
        if (bone && e < least) { least = e; *bone = q.bone; }
        const double t = std::max(k - std::fabs(d - e), 0.0) / k;
        d = std::min(d, e) - t * t * k * 0.25;
    };
    if (subset) for (const uint32_t i : *subset) one(prims_[i]);
    else for (const Prim& q : prims_) one(q);
    return d;
}
void Field::nearby(const Vec3& c, double r, std::vector<uint32_t>& out) const {
    out.clear();
    thread_local std::vector<double> d;
    d.resize(prims_.size());
    double least = 1e9;
    for (size_t i = 0; i < prims_.size(); ++i) { d[i] = prims_[i].dist(c); if (!prims_[i].cut) least = std::min(least, d[i]); }
    // La distancia a un elipsoide es aproximada: se deja margen de sobra.
    for (size_t i = 0; i < prims_.size(); ++i)
        if (prims_[i].cut ? d[i] < r * 2 + prims_[i].soft : d[i] < std::max(least, 0.0) + r * 3 + prims_[i].soft) out.push_back(uint32_t(i));
}
void Field::perBone(const Vec3& p, std::vector<double>& best) const {
    for (const Prim& q : prims_) if (!q.cut) { double& b = best[size_t(q.bone)]; b = std::min(b, q.dist(p)); }
}
}  // namespace art
