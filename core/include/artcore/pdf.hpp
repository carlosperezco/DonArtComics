// Escritor de PDF propio. Medidas en milímetros, Y hacia abajo.
#pragma once
#include "artcore/vectorize.hpp"
namespace art {
// Contenido vectorial de una página.
class PdfCanvas {
public:
    void save() { out_ += "q\n"; }
    void restore() { out_ += "Q\n"; }
    void clip(const std::vector<Polyline>& p);
    // trap: grosor extra del mismo color, para que dos zonas vecinas no dejen
    // una rendija clara entre ellas.
    void fill(const std::vector<CurvePath>& p, Color c, double scale, Point origin, double trap);
    void fill(const std::vector<Polyline>& p, Color c, bool evenOdd = false);
    void stroke(const std::vector<Polyline>& p, Color c, double width, bool closed);
    void gradient(double x, double y, double w, double h, Color top, Color bottom);
    // alpha: opacidad por píxel (mismo tamaño que la imagen) o vacío.
    void image(const Image& im, double x, double y, double w, double h, std::vector<uint8_t> alpha = {});
    // Copia el archivo JPEG tal cual, sin volver a comprimirlo.
    void jpeg(const std::string& bytes, int pw, int ph, int channels, double x, double y, double w, double h);
    void transform(double a, double b, double c, double d, double e, double f);
    void opacity(double v);
    // Lo que se dibuje hasta el próximo restore() se atenúa con esta máscara
    // (0 = transparente). Llamar después de save().
    void mask(int w, int h, std::vector<uint8_t> alpha, double x, double y, double mw, double mh);
private:
    friend class PdfWriter;
    struct Picture { Image im; std::vector<uint8_t> alpha; std::string jpeg; int channels = 3; };
    struct Mask { int w, h; std::vector<uint8_t> alpha; double x, y, mw, mh; };
    struct Shade { double y0, y1; Color a, b; };
    void number(double v);
    void point(Point p) { number(p.x); number(p.y); }
    void color(Color c, const char* op);
    void path(const std::vector<Polyline>& p, bool closed);
    std::string out_;
    std::vector<Picture> pictures_;
    std::vector<Shade> shades_;
    std::vector<Mask> masks_;
    std::vector<double> opacities_;
};
class PdfWriter {
public:
    explicit PdfWriter(std::string titleUtf8, std::string authorUtf8 = {});
    // bleed: franja de sangrado incluida por los cuatro lados. En el lienzo, el
    // origen es la esquina del corte final y el sangrado son valores negativos.
    void addPage(const PdfCanvas& c, double width, double height, double bleed = 0);
    void addPage(const Image& im, double width, double height, double bleed = 0);
    std::string finish();
private:
    size_t object(const std::string& body);
    size_t stream(const std::string& dict, const std::string& data);
    size_t picture(const Image& im, const std::vector<uint8_t>& alpha);
    std::string out_, info_;
    std::vector<size_t> offsets_, pages_;
};
}  // namespace art
