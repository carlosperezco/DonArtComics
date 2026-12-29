// Dibujo a mano y retoque sobre un panel: capas de trazos, sin interfaz.
// Va encima de la escena y no la modifica.
#pragma once
#include <memory>
#include "artcore/project.hpp"
#include "text.hpp"
namespace comic {
// Punto de un trazo. Se guarda en centésimas de milímetro, desde el centro del
// panel y con la altura que tenía al empezar a dibujar: así el dibujo sigue
// coincidiendo con la escena si el panel se mueve o cambia de tamaño.
struct InkPoint { int32_t x = 0, y = 0; uint8_t w = 255; };  // w: grosor, 255 = el del trazo
struct Stroke {
    enum class Kind : uint8_t { Line, Area, Erase } kind = Kind::Line;  // Area: rellena el contorno dibujado
    art::Color color{20, 18, 24};
    double width = 0.6;             // mm
    double opacity = 1;
    std::vector<InkPoint> points;
};
struct Layer {
    std::string name;
    bool visible = true;
    bool drafts = false;            // se ve también en el boceto y en la construcción
    std::vector<std::shared_ptr<const Stroke>> strokes;  // compartidos: deshacer no los copia
};
struct Sketch {
    std::vector<Layer> layers;      // de abajo arriba
    double height = 0;              // alto del panel, en mm, al que se dibujó
    uint64_t seen = 0;              // huella de la escena con la que se revisó por última vez
    bool empty() const;
};
// Paso de las medidas del dibujo a milímetros de página.
struct Placement {
    double x = 0, y = 0, scale = 1;
    Vec2 page(const InkPoint& p) const { return {x + p.x * 0.01 * scale, y + p.y * 0.01 * scale}; }
    InkPoint local(Vec2 p, double pressure) const;
};
Placement placement(const Sketch& s, const Rect& panel);
// Zona que cubre un trazo, como rellenos en milímetros de página.
Shape strokeShape(const Stroke& s, const Placement& at);

// Recoge las posiciones del lápiz o del ratón y las convierte en un trazo.
class Pen {
public:
    struct Options {
        double smooth = 0.4;        // 0..1: corrige el temblor de la mano
        double thin = 0.2;          // grosor sin apretar, respecto al máximo
        bool taper = true;          // sin presión: puntas afinadas
        double grain = 0.15;        // mm entre puntos guardados
    };
    Pen(Stroke base, Options o) : base_(std::move(base)), o_(o) {}
    // pressure < 0: el dispositivo no la mide (ratón).
    void add(Vec2 page, double pressure);
    // Recta desde el primer punto.
    void straight(Vec2 page, double pressure = -1);
    bool pressed() const { return pressed_; }
    Stroke stroke(const Placement& at) const;
private:
    struct Raw { Vec2 at; double pressure; };
    Stroke base_;
    Options o_;
    std::vector<Raw> raw_;
    bool pressed_ = false;
};
art::Json sketchToJson(const Sketch& s);
Sketch sketchFromJson(const art::Json& j);
}  // namespace comic
