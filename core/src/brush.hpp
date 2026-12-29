// Pincel: rellenos y trazos de grosor variable sobre una imagen. Uso interno del núcleo.
#pragma once
#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>
#include "artcore/detmath.hpp"
#include "artcore/scene.hpp"
namespace art {
struct Pt { double x = 0, y = 0; };
inline Pt operator+(Pt a, Pt b) { return {a.x + b.x, a.y + b.y}; }
inline Pt operator-(Pt a, Pt b) { return {a.x - b.x, a.y - b.y}; }
inline Pt operator*(Pt a, double k) { return {a.x * k, a.y * k}; }
inline double dot(Pt a, Pt b) { return a.x * b.x + a.y * b.y; }
inline double length(Pt a) { return std::sqrt(a.x * a.x + a.y * a.y); }
inline Pt unit(Pt a) { const double l = length(a); return l > 1e-9 ? a * (1 / l) : Pt{}; }
using Path2 = std::vector<Pt>;
using Clip2 = std::function<bool(int, int)>;
inline Color mixed(Color a, Color b, double t) {
    const auto f = [&](uint8_t x, uint8_t y) { return uint8_t(std::clamp(x + (y - x) * t + 0.5, 0.0, 255.0)); };
    return {f(a.r, b.r), f(a.g, b.g), f(a.b, b.b)};
}
inline Color scaled(Color a, double r, double g, double b) {
    const auto f = [](double v) { return uint8_t(std::clamp(v + 0.5, 0.0, 255.0)); };
    return {f(a.r * r), f(a.g * g), f(a.b * b)};
}
struct Canvas {
    int w = 0, h = 0;
    bool smooth = true;                       // falso: sin medias tintas, para convertirlo después en contornos
    std::vector<uint8_t> rgb;
    std::vector<uint8_t>* sky = nullptr;      // píxeles que siguen siendo cielo
    void put(size_t i, Color k, double a);
    void fill(const std::vector<Path2>& shapes, Color k, double alpha = 1, const Clip2& clip = nullptr);     // regla no nula
    void stroke(const Path2& p, const std::vector<double>& width, Color k, double alpha = 1, const Clip2& clip = nullptr);
private:
    std::vector<float> cover_;
};
Path2 curveThrough(const Path2& p, int steps);
// Grosor que nace y muere en punta: in y out son la parte del trazo que ocupa cada una.
std::vector<double> taper(size_t n, double width, double in = 0.35, double out = 0.5);
// x elevado a 3/4, solo con raíces: igual en todos los ordenadores.
inline double pow34(double x) { const double r = std::sqrt(std::max(x, 0.0)); return r * std::sqrt(r); }
}  // namespace art
