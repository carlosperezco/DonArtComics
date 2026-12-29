#include "artcore/detmath.hpp"
namespace art::det {
SinCos sincos(double x) {
    // Reducción a [-pi/4, pi/4] con pi/2 partido en dos y serie de Taylor.
    const double k = std::floor(x * (2.0 / kPi) + 0.5);
    const double r = (x - k * 1.57079632673412561417e+00) - k * 6.07710050650619224932e-11;
    const double z = r * r;
    double s = 0, c = 0;
    for (int n = 19; n >= 3; n -= 2) s = (s + 1.0) * (-z / double(n * (n - 1)));
    for (int n = 20; n >= 2; n -= 2) c = (c + 1.0) * (-z / double(n * (n - 1)));
    s = r + r * s;
    c = 1.0 + c;
    switch (int(k - 4.0 * std::floor(k / 4.0))) {
        case 0: return {s, c};
        case 1: return {c, -s};
        case 2: return {-s, -c};
        default: return {-c, s};
    }
}
static double atan01(double t) {
    // Dos divisiones del ángulo dejan |t| < 0.2 y la serie converge rápido.
    t = t / (1.0 + std::sqrt(1.0 + t * t));
    t = t / (1.0 + std::sqrt(1.0 + t * t));
    const double z = t * t;
    double a = 0;
    for (int n = 23; n >= 1; n -= 2) a = 1.0 / n - z * a;
    return 4.0 * t * a;
}
double atan2(double y, double x) {
    const double ax = std::fabs(x), ay = std::fabs(y);
    if (ax == 0 && ay == 0) return 0;
    double a = ay <= ax ? atan01(ay / ax) : kPi / 2 - atan01(ax / ay);
    if (x < 0) a = kPi - a;
    return y < 0 ? -a : a;
}
}  // namespace art::det
