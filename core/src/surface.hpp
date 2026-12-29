// Aspecto de las superficies: rasgos de la cara y dibujos repetidos. Uso interno.
#pragma once
#include <functional>
#include <memory>
#include <string>
#include "artcore/body.hpp"
#include "artcore/creature.hpp"
#include "artcore/font.hpp"
#include "field.hpp"
namespace art {
enum class Pattern : uint8_t { None, Brick, Stone, Tile, Wood, Cobble, Sand, Water, Plaster, Cloth, Knit, Stripes, Volley, Hair, Grass, Mail, Flowers, Leather, Leaves, Light, Thatch, Sheet, Curls, Bark, Mount, Rock, Bloom, Fruit, Asphalt, Glass, Feathers, Tiles, Checker, Glazed, Parquet, Paper, Dots, Gingham };
// Dibujo de dos colores, no una textura: se conserva en los estilos lisos.
inline bool isPrint(Pattern p) { return p == Pattern::Stripes || p == Pattern::Flowers || p == Pattern::Checker || p == Pattern::Paper || p == Pattern::Dots || p == Pattern::Gingham; }
Pattern patternByName(const std::string& name);
// Marca sobre la piel, lista para consultar punto a punto. El dibujo se enrolla
// en los brazos, las piernas y el cuello, y se proyecta de frente en el torso y la cabeza.
struct Ink {
    Mat4 inverse;                    // al sistema del hueso: eje Z a lo largo, +Y al frente, +X hacia fuera
    bool round = true, repeat = false;
    double z = 0, around = 0, radius = 0.05, most = 0.2, size = 0.1, cosTurn = 1, sinTurn = 0, opacity = 1, flip = 1, aspect = 1;
    bool belt = false;               // banda alrededor del torso: no pasa a los brazos
    bool raised = false;             // cicatriz: brilla más que la piel
    int bone = 0;
    Color color;
    std::vector<std::vector<Point>> paths;
    struct Level { int w = 0, h = 0; std::vector<uint8_t> rgba; };
    std::vector<Level> image;        // de mayor a menor, con el color multiplicado por la opacidad
};
std::vector<Ink> compileMarks(const Body& b, const Skin& s);
struct Paint { const Body* body = nullptr; const Face* face = nullptr; const Skin::FaceMap* map = nullptr; const std::vector<Ink>* ink = nullptr; int bone = 0; bool plain = false; };   // plain: los rasgos se dibujan aparte
// Dibujo cosido a una prenda: franjas alrededor de un hueso, o figuras planas
// (rectángulo, óvalo o contorno) proyectadas de frente sobre su plano XZ.
struct Trim {
    enum Kind : uint8_t { Band, Box, Oval, Path, Ring } kind = Box;
    Mat4 inverse;                    // al sistema de la figura
    Vec3 half;                       // medio ancho, alcance en profundidad y medio alto; Band: desde, hasta, largo del hueso
    bool fill = true, edge = true;
    double width = 0.0022;           // grosor de la línea, en metros
    double shade = 0;                // > 0: el color de la prenda, más oscuro o más claro
    int bone = -1;                   // Band: solo en este hueso
    Color color;
    std::vector<Point> path;
    std::shared_ptr<const std::function<double(const Vec3&)>> under;   // Ring: distancia por debajo del escote
};
std::shared_ptr<const std::vector<Trim>> compileTrims(const Json& wear, const Skin& s);
// Pelaje de un animal en su postura de reposo.
struct Hide {
    struct Zone { Mat4 inverse; Vec3 dims; double soft; Color color; };
    struct Own { Prim prim; Color color; bool shell, hard; };                    // volumen con color propio: crin, pico
    double fur = 0.5, grain = 1, amount = 0.5, scale = 1, edge = 0.005;
    int coat = 0;
    Color base, mark;
    std::vector<Zone> zones;
    std::vector<Own> own;
    std::vector<Prim> mouth;                                              // la ranura: por dentro es roja
    Color inside;
    double lip = 0;
    std::vector<Prim> rest;                                               // los del color principal: manda el más cercano
};
struct Look {
    Color color, second{255, 255, 255};
    Pattern pattern = Pattern::None;
    double size = 1, shine = 0;
    Paint paint;
    std::shared_ptr<const std::vector<Trim>> trims;
    std::shared_ptr<const Hide> hide;
    int bone = 0;
    bool keep = false, combed = false;               // peinado que se dibuja con su malla, sin mechones
    double lit = 0;                  // cristal: luz encendida por dentro
    bool busy() const { return pattern != Pattern::None || paint.body || trims || hide; }
};
struct Surface { Color color; Vec3 normal; double shine, glow; };
// Forma del ojo: inclinación, párpados, redondez, iris y altura.
struct EyeShape { double tilt, up, lo, round, iris, tall, lift; };
EyeShape eyeShape(int kind);
Look wearLook(const Body& b, const Json& wear, int part = -1);
// pixel: metros que ocupa un píxel, para apagar el detalle que no cabe.
// fine: estilos con sombreado continuo; si no, solo tonos planos.
void paintSkin(const Paint& p, const Vec3& rest, double pixel, bool fine, Surface& m);
void paintPattern(const Look& k, const Vec3& p, const Vec3& n, double pixel, bool fine, Surface& m, Vec3& bent);
void paintTrims(const Look& k, const Vec3& rest, double pixel, bool fine, Surface& m);
std::shared_ptr<const Hide> compileHide(const Creature& c, double jaw = 0);   // jaw: 0 boca cerrada, 1 abierta
void paintHide(const Hide& h, const Vec3& rest, const Vec3& n, double pixel, bool fine, Surface& m);
double cloud(double x, double y);
}  // namespace art
