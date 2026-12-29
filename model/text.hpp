// Textos de página: diálogos, pensamientos, cartelas, onomatopeyas y títulos.
#pragma once
#include "artcore/font.hpp"
#include "artcore/render.hpp"
namespace comic {
using Vec2 = art::Point;
struct Rect { double x = 0, y = 0, w = 0, h = 0; };

enum class Balloon : uint8_t { Speech, Thought, Shout, Whisper, Caption, None };
struct Text {
    Balloon balloon = Balloon::Speech;
    std::string text, font = "Comic Neue Bold";
    double size = 9;                       // puntos tipográficos
    double spacing = 0.95;
    int align = 1;                         // 0 izquierda, 1 centro, 2 derecha
    bool upper = false;                    // mostrar en mayúsculas
    bool autoHeight = true;
    Rect box;                              // mm, antes de girar
    double angle = 0;                      // grados, sentido antihorario
    art::Color color{20, 18, 24}, fill{255, 255, 255}, line{20, 18, 24};
    bool keepColor = false;                // sin pasar a gris en los paneles en blanco y negro
    double lineWidth = 0.5;                // contorno del globo o, sin globo, de las letras
    bool hasTail = true;
    Vec2 tail;                             // punta, en coordenadas de página
    bool contains(Vec2 p) const;
    void fit(const art::FontBook& fonts);  // ajusta el alto si autoHeight
    static Text make(Balloon b, const Rect& where);
};
// Una operación de dibujo en milímetros. El mismo resultado se pinta en píxeles
// y servirá para el PDF vectorial.
struct Shape {
    std::vector<art::Polyline> lines;
    art::Color color;
    double stroke = 0;                     // 0 = relleno; si no, grosor de la línea
    bool closed = true;
};
std::vector<Shape> textShapes(const Text& t, const art::FontBook& fonts);
// Parte de cada píxel que cubre una forma, 0..1, en un recuadro de la imagen.
struct Coverage { int x = 0, y = 0, w = 0, h = 0; std::vector<float> a; };
Coverage coverage(const Shape& s, double k, double ox, double oy, int width, int height);
void paint(art::Image& im, const Coverage& c, art::Color color, double opacity);
// k = píxeles por mm; el origen de página cae en (ox, oy) píxeles.
void paint(art::Image& im, const Shape& s, double k, double ox, double oy);
}  // namespace comic
