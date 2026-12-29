// Imágenes y logos colocados en la página.
#pragma once
#include <memory>
#include "artcore/bitmap.hpp"
#include "artcore/pdf.hpp"
#include "text.hpp"
namespace comic {
using Asset = art::Asset;
using Assets = std::map<std::string, std::shared_ptr<const Asset>>;  // nombre dentro del ZIP

struct Picture {
    std::string asset;
    Rect box;                   // mm, antes de girar
    double angle = 0;           // grados, sentido antihorario
    double opacity = 1;
    bool flip = false;          // espejo horizontal
    bool keepRatio = true;
    bool behind = false;        // detrás de los paneles, como fondo de página
    bool contains(Vec2 p) const;
};
Vec2 rotated(Vec2 p, Vec2 center, double degrees);
void paint(art::Image& im, const Picture& p, const Asset& a, double k, double ox, double oy);
void draw(art::PdfCanvas& out, const Picture& p, const Asset& a);
}  // namespace comic
