// Cuerpos con piel continua. El cuerpo es una superficie implícita: la unión
// suave de elipsoides y conos (huesos, músculos, facciones) sujetos a cada
// articulación. Se extrae una sola malla en postura neutra y después la mueve el
// esqueleto. La ropa usa el mismo campo, separado de la piel.
#pragma once
#include <array>
#include <map>
#include <memory>
#include "artcore/bitmap.hpp"
#include "artcore/json.hpp"
#include "artcore/scene.hpp"
namespace art {
// Descripción de cada parámetro: la ventana construye sus controles con esta tabla.
struct BodyParam {
    const char *key, *label, *group;
    double lo, hi, def, step;
    int digits;
    std::vector<const char*> options{};   // con nombres: es una lista
};
const std::vector<BodyParam>& bodyParams();
// Medidas en centímetros que se calculan solas y se pueden fijar a mano ("cm_...").
struct BodyMeasure { const char *key, *label; double lo, hi; };
const std::vector<BodyMeasure>& bodyMeasures();

struct Face {                 // estado de la cara: lo cambian las expresiones
    double eyeL = 1, eyeR = 1;            // 0 cerrado, 1 normal, 1.4 muy abierto
    double browLift = 0, browTilt = 0;    // tilt > 0: enfado; < 0: pena
    double browLiftR = 0;                 // diferencia de la ceja derecha
    double mouthCurve = 0, mouthOpen = 0, mouthWidth = 1, teeth = 0;
    double gazeX = 0, gazeY = 0;          // -1..1
    double smile = 0;                     // párpado de abajo hacia arriba: ojos que sonríen
    double pupil = 1;                     // tamaño de la pupila
    double mouthSkew = 0, mouthWave = 0;  // boca torcida, boca temblorosa
    double tongue = 0, fangs = 0;
    double blush = 0, sweat = 0, tears = 0, vein = 0;  // lágrimas: 1 una gota, 2 a mares
    double mark = 0;                      // ojos: 1 espiral, 2 corazón, 3 estrella, 4 apretados, 5 punto
};
Json faceToJson(const Face& f);
Face faceFromJson(const Json& j, const Face& base = {});

struct Body {
    std::map<std::string, double> params;      // lo que falta usa su valor normal
    std::map<std::string, Color> colors;       // piel, pelo, ojos, labios
    std::vector<Json> wear;                    // pelo, ropa y armadura, de dentro afuera
    std::vector<std::string> missing;          // huesos que faltan, con lo que cuelga
    // Tatuajes, cicatrices y pintura, de abajo arriba. Un dibujo de la biblioteca
    // va incrustado ("paths"); una imagen del usuario se nombra ("image").
    std::vector<Json> marks;
    std::map<std::string, std::shared_ptr<const Asset>> images;
    double get(const std::string& key) const;
    double measure(const std::string& key) const;   // en cm, fijada o calculada
    Color color(const std::string& key) const;
    static Body fromJson(const Json& j);
    Json toJson() const;
};

// Malla en postura neutra.
struct Skin {
    struct Bone { std::string name; Mat4 bind, inverse; double length = 0.1; };
    struct Layer { size_t firstTri = 0, tris = 0; int wear = -1, part = -1; };  // wear -1 = piel; part: pieza rígida
    std::vector<Bone> bones;
    std::vector<Vec3> pos, nrm;                // sistema del personaje
    std::vector<std::array<uint8_t, 4>> bone;
    std::vector<std::array<float, 4>> weight;
    std::vector<float> jaw;                    // cuánto sigue a la mandíbula
    std::vector<uint32_t> idx;
    std::vector<uint8_t> owner;                // hueso dominante de cada triángulo
    std::vector<Layer> layers;
    Vec3 jawAxis;
    size_t skinVertices = 0;                   // los primeros son de la piel; después, la ropa
    double hipZ = 0, neckZ = 0, unit = 1;      // unit: 1 para 175 cm
    double neckR = 0.06, neckLong = 0.08, tall = 1.75;
    // Altura del borde de un escote en un punto: rodea el cuello, baja por delante y sube hacia los hombros.
    double collarZ(double height, const Vec3& p) const;    // height: en largos de cuello
    // Rasgos de la cara, en unidades de alto de cabeza desde su centro.
    struct FaceMap { Vec3 center; double unit = 1, eyeX = 0, eyeZ = 0, eyeW = 0, browZ = 0, mouthZ = 0, mouthW = 0, noseZ = 0, noseW = 0; Vec3 nipple; double nippleR = 0, chestW = 0, ribZ = 0, span = 0, muscle = 0; } face;     // nipple y lo que sigue: solo en un hombre adulto
    // Medidas del tronco en reposo, en metros, para dibujar el pecho, el abdomen y la espalda.
    struct Trunk { double chestW = 0, chestD = 0, waistW = 0, hipW = 0, hipZ = 0, waistZ = 0, ribZ = 0, shoulderZ = 0, muscle = 0, defined = 0; bool man = false, adult = false; Vec3 nipple; } trunk;
};
// Sitios donde se puede poner una marca o que pueden faltar.
struct BodyPlace { const char *bone, *label; };
const std::vector<BodyPlace>& markPlaces();
const std::vector<BodyPlace>& missingPlaces();
// Con memoria interna: el mismo cuerpo solo se calcula una vez.
// coarse > 1: menos detalle, para personajes muy lejanos. 0: la completa si ya está hecha y, si no, una rápida.
std::shared_ptr<const Skin> bodySkin(const Body& b, int coarse = 1);
// Cuánto se ensanchan peinados y gorros para seguir a una cabeza más ancha de lo normal.
double headWide(const Body& b);
// Articulaciones (nodos sin forma, padres antes que hijos). parent = índice + 1.
std::vector<Node> bodySkeleton(const Body& b);
// Cambia el cuerpo de un personaje conservando su pose y lo que lleva colgado.
void setBody(Scene& s, Id root, const Body& b);
// Cuánto se separan los brazos caídos de un tronco ancho, y cómo aplicarlo a una pose.
double armSpread(const Body& b);
void spreadArms(Scene& s, Id root, double from, double to);
// Vértices y normales de la piel en el sistema global, con la pose actual.
struct PosedSkin { std::shared_ptr<const Skin> skin; std::vector<Vec3> pos, nrm; std::vector<uint32_t> nodeOf; };
PosedSkin poseSkin(const Scene& s, size_t rootIndex, const std::vector<Mat4>& world, int coarse = 1);
}  // namespace art
