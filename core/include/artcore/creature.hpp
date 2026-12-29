// Animales y criaturas con piel continua: un esqueleto propio, volúmenes sujetos
// a cada hueso y un pelaje con colores y dibujo. Todo se describe en la biblioteca.
#pragma once
#include <map>
#include "artcore/body.hpp"
#include "artcore/mesh.hpp"
namespace art {
struct Creature {
    // En reposo el hueso va de "at" a "to", en el sistema del animal, que mira a -Y.
    struct Bone { std::string name; int parent = -1; Vec3 at, to; };
    struct Part { SculptPart shape; int bone = 0; std::string color; };   // color vacío: el del pelaje
    // Zona de otro color: un elipsoide de borde suave en la postura de reposo.
    struct Tint { std::string color; Vec3 pos, dims, euler; double soft = 0.1; bool both = false; };
    struct Detail { Vec3 at, half; double cell = 0.01; };                 // zona con malla más fina
    std::vector<Bone> bones;
    std::vector<Part> parts;
    std::vector<Tint> tints;
    std::vector<Detail> details;
    // Boca: una ranura de "at" (comisura) a "to" (punta); lo de debajo sigue al hueso "mandibula".
    struct Mouth { Vec3 at, to; double wide = 0, gap = 0.002, open = 30; } mouth;   // wide 0: sin boca; open: grados
    double head = 1;                                                      // tamaño de la cabeza: crías y estilo infantil
    double cell = 0.01, flex = 0.05, fur = 0.5, grain = 1, shine = 0.1;   // flex: metros que se reparte el giro
    // Lo que elige el usuario
    std::map<std::string, Color> colors;                                  // "pelo" y los que nombren las partes
    std::map<std::string, std::string> painted;                           // piezas rígidas que siguen a un color (alas, pico)
    int coat = 0;                                                         // índice de coatNames()
    double coatAmount = 0.5, coatSize = 1;
    std::string shapeKey;                                                 // identifica la malla
    Color color(const std::string& k) const { const auto i = colors.find(k); return i == colors.end() ? Color{160, 130, 100} : i->second; }
    static Creature fromJson(const Json& j);
    Json toJson() const;
};
const std::vector<const char*>& coatNames();
// Nombre visible de un color ("vientre": "Vientre").
std::string coatPart(const std::string& key);
void setCreature(Scene& s, Id root, const Creature& c);                   // cambia colores, dibujo y tamaño de la cabeza
Json creatureAsset(const Scene& s, Id root, const std::string& title);    // para guardarlo en la biblioteca, sin pose
Creature grownHead(const Creature& c);                                    // con el tamaño de la cabeza ya aplicado
bool ofHead(const Creature& c, const std::string& bone);                  // cuelga de la cabeza
Mat4 boneRest(const Creature::Bone& b);                                   // eje Z a lo largo del hueso, X a la izquierda
std::shared_ptr<const Skin> creatureSkin(const Creature& c, int coarse = 1);
std::vector<Node> creatureSkeleton(const Creature& c);                    // parent = índice + 1
}  // namespace art
