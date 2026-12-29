// Primitivas paramétricas convexas y su triangulación.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include "artcore/math.hpp"
namespace art {
enum class ShapeType : uint8_t { None, Box, Sphere, Cylinder, Capsule, Prism, Plane, Ball, Torus, Arc, Blade, Slab, Hip, Sculpt };
// dims según el tipo (metros). Todas apoyan en z=0 salvo Sphere, centrada.
//   Box x,y,z | Sphere rx,ry,rz | Cylinder r_base,r_punta,alto (punta 0 = cono)
//   Capsule r_origen,r_final,largo (+Z, útil para huesos)
//   Prism x,y,z (tejado a dos aguas, cumbrera en X) | Plane x,y
//   Ball radio, aplastamiento 0..0.8, alargamiento 0..1: apoya en z=0 y conserva
//     el volumen; aplastada se ensancha y su apoyo es plano
//   Blade alto, ancho, grosor: hoja de hacha en YZ, filo curvo hacia +Y
//   Torus radio, grosor | Arc radio, ancho, grados: media luna plana en XY (estelas)
//   Slab panel vertical con contornos libres y huecos (paredes, marcos): los
//     contornos van en XZ, en metros por dims.x y dims.z, y dims.y es el grosor,
//     desde y=0 hacia +Y. No deben cruzarse; uno dentro de otro es un hueco.
//   Sculpt formas orgánicas y terrenos; dims es solo el aumento (1,1,1)
//   Hip x,y,z: tejado a cuatro aguas, cumbrera en el lado largo
struct Flat { double x = 0, z = 0; };
using Contours = std::vector<std::vector<Flat>>;
// Unión suave de elipsoides, conos y cajas, con recortes y rugosidad; o un terreno.
struct SculptPart {
    uint8_t kind = 0;                 // 0 elipsoide, 1 cono redondeado (pos, to), 2 caja, 3 perfil (path extendido en X)
    uint8_t step = 0;                 // 0 suma, 1 recorta, 2 suma después de recortar
    bool both = false;                // también su reflejo en X
    Vec3 pos, to, euler, dims;        // radios, medios lados o los dos radios del cono; euler en grados
    double soft = 0.05, round = 0;    // round: 0..1 de la medida menor; en un perfil, metros
    std::shared_ptr<const std::vector<Vec3>> path{};
};
struct Sculpt {
    std::vector<SculptPart> parts;
    double cell = 0.05;               // tamaño del detalle, en metros
    double rough = 0, grain = 1;      // altura (m) y frecuencia (1/m) de la rugosidad; en un terreno, 0..1
    int seed = 0;
    Vec3 land;                        // ancho, fondo y alto si es un terreno
    int relief = 0;                   // picos, colina, meseta, volcán, sierra
    std::string key;                  // descripción completa: identifica la malla
};
struct Shape {
    ShapeType type = ShapeType::None;
    Vec3 dims{1, 1, 1};
    int segments = 32;
    std::shared_ptr<const Contours> outline{};   // solo Slab
    std::shared_ptr<const Sculpt> sculpt{};      // solo Sculpt
};
struct Mesh {
    std::vector<Vec3> pos, nrm;       // mismo tamaño
    std::vector<uint32_t> idx;        // triángulos antihorarios vistos desde fuera
    bool closed = true;               // permite descartar caras traseras
};
Mesh buildMesh(const Shape& s);
Mesh sculptMesh(const Sculpt& s);
}  // namespace art
