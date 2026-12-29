// Edificios configurables: una descripción corta de la que salen todas las piezas.
// El proyecto guarda la descripción; las piezas se vuelven a calcular al abrirlo.
#pragma once
#include <map>
#include "artcore/json.hpp"
#include "artcore/scene.hpp"
#include "artcore/terrain.hpp"
namespace art {
// La ventana construye sus controles con esta tabla. Con "options" es una lista.
struct BuildingParam {
    const char *key, *label, *group;
    double lo, hi, def, step;
    int digits;
    std::vector<const char*> options;
};
// Clases de elemento que se describen así. "" es un edificio; las demás, naturaleza.
struct BuildingKind { const char *key, *label; };
const std::vector<BuildingKind>& buildingKinds();
const std::vector<BuildingParam>& buildingParams(const char* kind = "");
struct BuildingPart { const char *key, *label; Color color; const char* pattern; };
const std::vector<BuildingPart>& buildingParts(const char* kind = "");    // materiales: color y dibujo de cada parte

struct Building {
    std::string kind;                                // "", "habitacion", "arbol", "montana", "roca" o "terreno"
    std::map<std::string, double> params;
    std::map<std::string, Color> colors;
    std::map<std::string, std::string> patterns;
    std::map<std::string, double> open;              // puertas y ventanas abiertas una a una, 0..1
    std::string sign;                                // rótulo
    std::shared_ptr<const Terrain> land;             // zonas y calles, si es un terreno
    double get(const std::string& key) const;
    Color color(const std::string& part) const;
    std::string pattern(const std::string& part) const;
    Json toJson() const;
    static Building fromJson(const Json& j);         // rechaza lo que no conoce
};
// Piezas, con el padre antes que el hijo y "parent" = posición + 1 (0 = raíz).
std::vector<Node> buildingNodes(const Building& b);
// Construye o rehace el edificio de un elemento. Las piezas con el mismo nombre
// conservan su identificador; lo que cuelgue de una que desaparece pasa a la raíz.
void setBuilding(Scene& s, Id root, const Building& b);
// Puerta, ventana o portón al que pertenece una pieza (0 si no es ninguno) y cuánto está abierto.
Id openingOf(const Scene& s, Id piece);
double openness(const Scene& s, Id opening);
}  // namespace art
