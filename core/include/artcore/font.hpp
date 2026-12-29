// Fuentes. FreeType solo lee los contornos sin escalar; el relleno es propio,
// así el texto también es determinístico y sirve para exportar vectores.
#pragma once
#include <map>
#include <memory>
#include <string>
#include <vector>
#include "artcore/io.hpp"
namespace art {
struct Point { double x = 0, y = 0; };
using Polyline = std::vector<Point>;

class Font {
public:
    ~Font();
    struct Glyph { double advance = 0; std::vector<Polyline> outline; };  // unidades de "em", Y hacia abajo
    double ascent() const { return ascent_; }
    double descent() const { return descent_; }    // positivo hacia abajo
    double lineHeight() const { return height_; }
    const Glyph& glyph(char32_t c) const;
    double kerning(char32_t a, char32_t b) const;
private:
    friend class FontBook;
    struct Impl;
    Font();
    std::unique_ptr<Impl> impl_;
    double ascent_ = 0, descent_ = 0, height_ = 0;
};

// Catálogo de fuentes por nombre ("Comic Neue Bold"). Se puede usar desde varios hilos.
class FontBook {
public:
    FontBook();
    ~FontBook();
    int addFolder(const fs::path& dir);                 // recursivo; devuelve cuántas añade
    int addSystem();
    std::vector<std::string> names() const;
    bool has(const std::string& name) const;
    std::shared_ptr<const Font> get(const std::string& name) const;  // si falta, la primera disponible
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

std::u32string decodeUtf8(const std::string& s);        // sustituye los bytes no válidos

struct TextLayout { std::vector<Polyline> outline; double width = 0, height = 0; int lines = 0; };
// Texto en varias líneas dentro de "width". Origen arriba a la izquierda.
// align: 0 izquierda, 1 centro, 2 derecha. width <= 0: sin ajuste de línea.
TextLayout layoutText(const Font& f, const std::string& utf8, double size, double width, int align, double spacing);
}  // namespace art
