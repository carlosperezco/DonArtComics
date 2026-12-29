// Líneas de construcción sobre los personajes, según tres métodos clásicos de
// dibujo. Son curvas en 3D: siguen el cuerpo, la pose y la cámara.
#pragma once
#include "artcore/scene.hpp"
namespace art {
enum class Method : uint8_t {
    Loomis,    // bola y cruz de la cabeza, óvalos del tronco, articulaciones
    Reilly,    // curvas que enlazan las partes de la cara y del cuerpo
    Bridgman   // bloques: cabeza, pecho, pelvis y miembros
};
struct GuidePoint {
    Vec3 p;
    Vec3 n1, n2;      // caras a las que pertenece; nulas = la línea no tiene reverso
};
struct GuideLine {
    std::vector<GuidePoint> points;
    double weight = 1;                 // 1 principal, menos para las auxiliares
    Id character = 0;
};
// eye: posición de la cámara (los contornos de los óvalos dependen de ella).
std::vector<GuideLine> constructionLines(const Scene& s, Method m, const Camera& eye);
// Oculta los personajes para dibujar solo el escenario.
Scene withoutCharacters(const Scene& s);
// Un punto se ve si ningún otro elemento de la escena lo tapa; su propio
// personaje no cuenta (las guías son como una hoja transparente sobre él).
std::vector<char> pointsSeen(const Scene& s, const Camera& eye, const std::vector<std::pair<Vec3, Id>>& points);
}  // namespace art
