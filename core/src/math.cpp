#include "artcore/math.hpp"
namespace art {
Quat Quat::normalized() const {
    const double n = std::sqrt(norm2());
    if (!(n > 0)) return {};
    const double i = 1.0 / n;
    return {w * i, x * i, y * i, z * i};
}
Vec3 Quat::rotate(const Vec3& v) const {
    const Vec3 u{x, y, z}, t = cross(u, v) * 2.0;
    return v + t * w + cross(u, t);
}
Quat Quat::axisAngle(const Vec3& axis, double angle) {
    const Vec3 a = art::normalized(axis);
    const auto [s, c] = det::sincos(angle * 0.5);
    return {c, a.x * s, a.y * s, a.z * s};
}
Quat Quat::euler(double rx, double ry, double rz) {
    return axisAngle({0, 0, 1}, rz) * axisAngle({0, 1, 0}, ry) * axisAngle({1, 0, 0}, rx);
}
Quat Quat::fromMatrix(const Mat4& t) {
    const auto& m = t.m;
    const double tr = m[0][0] + m[1][1] + m[2][2];
    Quat q;
    if (tr > 0) {
        const double s = std::sqrt(tr + 1.0) * 2;
        q = {0.25 * s, (m[2][1] - m[1][2]) / s, (m[0][2] - m[2][0]) / s, (m[1][0] - m[0][1]) / s};
    } else if (m[0][0] > m[1][1] && m[0][0] > m[2][2]) {
        const double s = std::sqrt(1.0 + m[0][0] - m[1][1] - m[2][2]) * 2;
        q = {(m[2][1] - m[1][2]) / s, 0.25 * s, (m[0][1] + m[1][0]) / s, (m[0][2] + m[2][0]) / s};
    } else if (m[1][1] > m[2][2]) {
        const double s = std::sqrt(1.0 + m[1][1] - m[0][0] - m[2][2]) * 2;
        q = {(m[0][2] - m[2][0]) / s, (m[0][1] + m[1][0]) / s, 0.25 * s, (m[1][2] + m[2][1]) / s};
    } else {
        const double s = std::sqrt(1.0 + m[2][2] - m[0][0] - m[1][1]) * 2;
        q = {(m[1][0] - m[0][1]) / s, (m[0][2] + m[2][0]) / s, (m[1][2] + m[2][1]) / s, 0.25 * s};
    }
    return q.normalized();
}
Vec3 Quat::toEuler() const {
    const Mat4 m = Pose{*this, {}}.matrix();
    const double c = std::sqrt(m.m[0][0] * m.m[0][0] + m.m[1][0] * m.m[1][0]);
    const double ry = det::atan2(-m.m[2][0], c);
    if (c < 1e-9) return {det::atan2(-m.m[1][2], m.m[1][1]), ry, 0};  // bloqueo de cardán
    return {det::atan2(m.m[2][1], m.m[2][2]), ry, det::atan2(m.m[1][0], m.m[0][0])};
}
Mat4 Pose::matrix() const {
    const double x = rot.x, y = rot.y, z = rot.z, w = rot.w;
    Mat4 r;
    r.m[0][0] = 1 - 2 * (y * y + z * z); r.m[0][1] = 2 * (x * y - w * z); r.m[0][2] = 2 * (x * z + w * y);
    r.m[1][0] = 2 * (x * y + w * z); r.m[1][1] = 1 - 2 * (x * x + z * z); r.m[1][2] = 2 * (y * z - w * x);
    r.m[2][0] = 2 * (x * z - w * y); r.m[2][1] = 2 * (y * z + w * x); r.m[2][2] = 1 - 2 * (x * x + y * y);
    r.m[0][3] = pos.x; r.m[1][3] = pos.y; r.m[2][3] = pos.z;
    return r;
}
}  // namespace art
