// Funciones trigonométricas propias. Las de la biblioteca del sistema cambian
// entre glibc y UCRT en el último bit, y eso rompería el render determinístico.
// Solo se usan + - * / sqrt y floor, que IEEE 754 define de forma exacta.
#pragma once
#include <cfloat>
#include <cmath>
#ifdef __FAST_MATH__
#error "artcore no admite -ffast-math: el render dejaría de ser determinístico"
#endif
#if FLT_EVAL_METHOD != 0
#error "artcore necesita aritmética SSE2/NEON (FLT_EVAL_METHOD == 0)"
#endif
namespace art {
constexpr double kPi = 3.14159265358979323846;
constexpr double rad(double deg) { return deg * (kPi / 180.0); }
namespace det {
struct SinCos { double s, c; };
SinCos sincos(double x);
inline double sin(double x) { return sincos(x).s; }
inline double cos(double x) { return sincos(x).c; }
double atan2(double y, double x);
}  // namespace det
}  // namespace art
