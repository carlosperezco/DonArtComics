// Render por CPU. Misma escena + cámara + estilo + tamaño = mismos píxeles,
// sin importar el número de hilos.
#pragma once
#include <functional>
#include <utility>
#include "artcore/io.hpp"
#include "artcore/json.hpp"
#include "artcore/scene.hpp"
namespace art {
enum class Tone : uint8_t { Cel, Dots, Ink, None };
// Dibujo en 2D sobre la maqueta: líneas de pincel, cara, pelo y pliegues trazados.
enum class Drawing : uint8_t { None, Brush, Pen };
struct Style {
    std::string name;
    Tone tone = Tone::Cel;
    Drawing drawing = Drawing::None;   // Brush: tinta y color plano; Pen: bolígrafo con tramas
    bool color = true;          // falso = escala de grises
    int bands = 2;              // 0 = degradado continuo
    double ambient = 0.15;
    double inkThreshold = 0.4;  // tono Ink: por debajo, negro
    double dotMm = 0.8;         // tono Dots: separación de la trama
    Color shadowTint{140, 135, 175};
    Color ink{20, 18, 24}, paper{255, 255, 255};
    bool background = true;
    double lineMm = 0.35;       // grosor sobre el papel; 0 = sin línea
    double lineWobble = 0;      // 0..1, variación del trazo natural
    double creaseDeg = 35;      // ángulo mínimo para dibujar una arista
    // Realismo. Con todo a cero, el dibujo es plano como en la línea clara.
    double softSun = 0;         // tamaño aparente del sol en grados: sombras suaves
    double occlusion = 0;       // 0..1, oscurece rincones y contactos
    double gloss = 1;           // intensidad de los brillos
    double haze = 0;            // metros a los que el aire empieza a aclarar; 0 = nada
    bool texture = true;        // ladrillo, madera, tejido...
    bool clouds = false;
    static Style fromJson(const Json& j);
};
struct RenderSettings {
    int width = 900, height = 600;
    double dpi = 150;
    int samples = 3;            // submuestras por lado (antialias)
    int threads = 0;            // 0 = todos los núcleos
    // Con samples = 1: marca los píxeles del degradado del cielo (width*height).
    std::vector<uint8_t>* sky = nullptr;
    int shadowTile = 1;         // con samples = 1: 4 calcula sombras por bloques de 4x4
    bool draft = false;         // mientras se arrastra: pieles rápidas si las completas no están hechas
    std::function<bool()> cancelled;   // se consulta a menudo; si dice que sí, devuelve una imagen vacía
    int detail = 1;             // multiplica las caras de esferas, cilindros y cápsulas
};
// Ruido suave en [-1, 1], función pura de la posición (trazos naturales).
double smoothNoise(double x, double y);

// Colores del cielo con las nubes, la lluvia y la hora de la escena.
std::pair<Color, Color> weatherSky(const Scene& s);
// Tono de las gotas y los copos en el dibujo por zonas (RenderSettings::sky), con tinta plana.
Color dropTone(const Scene& s, const Style& st);

// Dibujos de superficie: clave de "pattern" y nombre visible.
const std::vector<std::pair<const char*, const char*>>& patternNames();

// Consultas para la interfaz, en píxeles de una vista de w x h.
Vec3 projectPoint(const Camera& cam, int w, int h, const Vec3& p);  // z > 0: delante
struct Hit { Id node = 0; Vec3 point; };
Hit pick(const Scene& s, const Camera& cam, int w, int h, double x, double y);

Image render(const Scene& scene, const Camera& cam, const Style& style, const RenderSettings& rs);
}  // namespace art
