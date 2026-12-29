// Plano de la escena: cada elemento por su contorno, visto desde arriba, de frente o de lado.
// Nada tapa a nada y se calcula en milisegundos, sin dibujar en 3D.
#pragma once
#include "artcore/terrain.hpp"
namespace art {
enum class PlanSide : uint8_t { Top, Front, Side };
// Coordenadas del plano, en metros: a la derecha y hacia arriba.
Point2 onPlan(PlanSide side, const Vec3& p);
struct PlanPiece {
    Id node = 0;
    uint32_t group = 0;                 // índice en Plan::groups
    std::vector<Point2> hull[3];        // envolvente convexa, antihoraria, por vista
    bool inner[3] = {false, false, false};   // queda dentro de otra del mismo grupo: no hace falta dibujarla
    Color color;
    std::string label;                  // en los suelos, su nombre: mar, acera
    std::vector<std::vector<Point2>> rings;  // en los suelos, su forma exacta desde arriba (los de dentro son huecos)
    bool busy = false;                  // calzada o agua: no es sitio para una casa
    double top = 0;                     // altura de su punto más alto
    bool line = false;                  // solo la línea: paredes, suelo y techo de una habitación
};
struct PlanGroup {
    enum class Kind : uint8_t { Object, Person, Animal, Building, Room, Ground } kind = Kind::Object;
    Id node = 0;                        // conjunto que se elige con un clic
    std::string name;
    bool locked = false;                // el ratón lo ignora
    bool floor = false;                 // calle, césped, plaza: muy ancho y casi sin altura
    Color color;
    Point2 lo[3], hi[3];                // caja que lo contiene, por vista
    size_t first = 0, count = 0;        // sus piezas, seguidas
    double area(PlanSide s) const { const size_t k = size_t(s); return (hi[k].x - lo[k].x) * (hi[k].y - lo[k].y); }
};
struct Plan {
    std::vector<PlanPiece> pieces;
    std::vector<PlanGroup> groups;
    const PlanGroup* find(Id group) const;
    // Caja de todo menos los suelos y fondos (si no hay otra cosa, la de los suelos); falso si no hay nada.
    bool bounds(PlanSide s, Point2& lo, Point2& hi) const;
    // Desde arriba, amplía una caja hasta donde el suelo cambia (la orilla, el bordillo) si está a menos de "reach" metros.
    void reachBorders(Point2& lo, Point2& hi, double reach) const;
    // Pieza bajo un punto, con un margen: del grupo prefer si está ahí; si no, del más pequeño.
    Id pick(PlanSide s, const Point2& p, double margin, Id prefer = 0) const;
};
Plan planOf(const Scene& s);
// Conjunto que se elige con el primer clic: el de más arriba, salvo dentro de una
// habitación o un edificio, donde cada mueble cuenta por separado.
Id groupOf(const Scene& s, Id id);
}  // namespace art
