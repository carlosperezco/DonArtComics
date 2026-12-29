// Sentar a un personaje: dónde se puede, hacia dónde mira y a qué altura queda.
#pragma once
#include "artcore/rig.hpp"
namespace art {
struct Seat {
    Vec3 edge;                  // borde por donde caen las piernas, a la altura del asiento
    Vec3 forward{0, -1, 0};     // hacia dónde mira quien se sienta (horizontal)
    double depth = 0.4;         // fondo del asiento desde ese borde
    double floor = 0;           // altura del suelo donde se apoya el mueble
};
// Superficie para sentarse del conjunto dado (silla, sofá, cama, murete...), la más cercana al punto.
// Falso si no tiene ninguna: hace falta un llano de 25 cm, entre 15 y 95 cm del suelo y con sitio encima.
bool findSeat(const Scene& s, Id unit, const Vec3& near_, Seat& out);
// Pone la pose y coloca al personaje. Si es bajo para el asiento, le cuelgan los pies; si es alto, los adelanta.
void sit(Scene& s, Id person, const Rig& rig, const Json& pose, const Seat& seat);
}  // namespace art
