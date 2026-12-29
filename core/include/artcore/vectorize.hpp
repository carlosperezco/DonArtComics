// Convierte una imagen de colores planos en regiones con contornos curvos.
#pragma once
#include <vector>
#include "artcore/font.hpp"
#include "artcore/scene.hpp"
namespace art {
struct CurvePath {
    struct Segment { bool curve; Point c1, c2, end; };  // si no es curva, solo cuenta "end"
    Point start;
    std::vector<Segment> segments;
};
struct Region { Color color; std::vector<CurvePath> paths; };  // relleno par-impar
// skip: píxeles que se ignoran (mismo tamaño) o nullptr. tolerance en píxeles.
// Las regiones salen de mayor a menor superficie. Devuelve falso si hay más de
// maxColors colores: la imagen no es plana y conviene dejarla como está.
bool vectorize(const Image& im, const std::vector<uint8_t>* skip, double tolerance, size_t maxColors, std::vector<Region>& out);
}  // namespace art
