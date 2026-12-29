// Vectores, cuaterniones y transformaciones homogéneas.
// Convenio: sistema dextrógiro, Z hacia arriba, metros y radianes.
#pragma once
#include "artcore/detmath.hpp"
namespace art {
struct Vec3 {
    double x = 0, y = 0, z = 0;
    Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator-() const { return {-x, -y, -z}; }
    Vec3 operator*(double s) const { return {x * s, y * s, z * s}; }
    bool operator==(const Vec3& o) const { return x == o.x && y == o.y && z == o.z; }
};
inline double dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 cross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline double length(const Vec3& a) { return std::sqrt(dot(a, a)); }
inline Vec3 normalized(const Vec3& a) {
    const double l = length(a);
    return l > 0 ? a * (1.0 / l) : Vec3{0, 0, 1};
}

// Matriz homogénea 4x4 (fila, columna). La última fila siempre es [0 0 0 1].
struct Mat4 {
    double m[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
    Mat4 operator*(const Mat4& b) const {
        Mat4 r;
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 4; ++j)
                r.m[i][j] = m[i][0] * b.m[0][j] + m[i][1] * b.m[1][j] + m[i][2] * b.m[2][j] +
                            (j == 3 ? m[i][3] : 0.0);
        return r;
    }
    Vec3 rotate(const Vec3& v) const {
        return {m[0][0] * v.x + m[0][1] * v.y + m[0][2] * v.z,
                m[1][0] * v.x + m[1][1] * v.y + m[1][2] * v.z,
                m[2][0] * v.x + m[2][1] * v.y + m[2][2] * v.z};
    }
    Vec3 translation() const { return {m[0][3], m[1][3], m[2][3]}; }
    Vec3 point(const Vec3& v) const { return rotate(v) + translation(); }
    // Válida solo para transformaciones rígidas: R^T, -R^T t.
    Mat4 rigidInverse() const {
        Mat4 r;
        for (int i = 0; i < 3; ++i) {
            for (int j = 0; j < 3; ++j) r.m[i][j] = m[j][i];
            r.m[i][3] = -(m[0][i] * m[0][3] + m[1][i] * m[1][3] + m[2][i] * m[2][3]);
        }
        return r;
    }
};

struct Quat {
    double w = 1, x = 0, y = 0, z = 0;
    Quat operator*(const Quat& b) const {
        return {w * b.w - x * b.x - y * b.y - z * b.z, w * b.x + x * b.w + y * b.z - z * b.y,
                w * b.y - x * b.z + y * b.w + z * b.x, w * b.z + x * b.y - y * b.x + z * b.w};
    }
    Quat conj() const { return {w, -x, -y, -z}; }
    double norm2() const { return w * w + x * x + y * y + z * z; }
    Quat normalized() const;
    Vec3 rotate(const Vec3& v) const;
    static Quat axisAngle(const Vec3& axis, double angle);
    static Quat euler(double rx, double ry, double rz);  // R = Rz * Ry * Rx
    static Quat fromMatrix(const Mat4& m);
    Vec3 toEuler() const;  // inversa de euler(); y en [-90, 90] grados
};

// Pose de un elemento respecto a su padre. Sin escala: las medidas son
// parámetros de la forma, así no deforman a los hijos de la cadena.
struct Pose {
    Quat rot;
    Vec3 pos;
    Mat4 matrix() const;
    static Pose fromMatrix(const Mat4& m) { return {Quat::fromMatrix(m), m.translation()}; }
};
}  // namespace art
