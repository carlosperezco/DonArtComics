// Terreno plano por zonas: césped, arena, agua... y calles con sus aceras y cruces.
// Es una descripción corta; las piezas que se dibujan salen de ella, como en los edificios.
#pragma once
#include <string>
#include <vector>
#include "artcore/json.hpp"
#include "artcore/scene.hpp"
namespace art {
struct Point2 { double x = 0, y = 0; };
struct LandMaterial { const char *key, *label; Color color; const char* pattern; double size; Color second; };
const std::vector<LandMaterial>& landMaterials();
const LandMaterial& landMaterial(const std::string& key);            // el primero si no lo conoce

struct LandItem {
    enum class Kind : uint8_t {
        Zone,                          // contorno cerrado
        Beyond,                        // una línea: todo lo que hay a su izquierda, hasta el horizonte (el mar)
        Road,                          // recorrido con ancho
        Crossing                       // paso de cebra: un punto, sobre la calle más cercana
    } kind = Kind::Zone;
    std::string name, material = "cesped";
    std::vector<Point2> points;
    bool curved = false;
    bool tinted = false;               // con color propio
    Color color;
    double edge = 0;                   // metros de orilla o borde alrededor de una zona
    std::string edgeMaterial = "arena";
    double width = 7, walk = 2;        // calle y cada acera; walk = 0: sin aceras
    bool lines = true, endless = false;    // raya discontinua; sigue recta hasta el horizonte
    size_t least() const { return kind == Kind::Zone ? 3 : kind == Kind::Crossing ? 1 : 2; }
};
struct Terrain {
    std::string base = "cesped";
    bool tinted = false;
    Color color;
    std::vector<LandItem> items;       // de abajo arriba; las calles van siempre encima de las zonas
    Json toJson() const;
    static Terrain fromJson(const Json& j);
};
// Línea que se ve: suavizada si es curva.
std::vector<Point2> landLine(const LandItem& i);
std::vector<Point2> roadLine(const LandItem& i);                     // y con lo que sigue hasta el horizonte
// Dónde queda un paso de cebra: centro, dirección de la calle y su media anchura. false: no hay calle cerca.
struct CrossingSpot { Point2 at, along; double half = 0; };
bool crossingSpot(const Terrain& t, const LandItem& crossing, CrossingSpot& out);
// Contorno de una zona, también de las que llegan al horizonte.
std::vector<Point2> landOutline(const LandItem& i);
bool crossesItself(const std::vector<Point2>& ring);                 // contorno cerrado que se pisa
double landArea(const std::vector<Point2>& ring);                    // con signo: positiva si es antihorario
std::vector<Node> terrainNodes(const Terrain& t);                    // como buildingNodes
}  // namespace art
