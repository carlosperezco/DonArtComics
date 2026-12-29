// Composición de páginas y exportación. Sin interfaz.
#pragma once
#include <functional>
#include "artcore/pdf.hpp"
#include "comic.hpp"
namespace comic {
using StyleMap = std::map<std::string, art::Style>;
// Lo que el dibujo necesita además del documento.
struct Resources {
    StyleMap styles;
    std::shared_ptr<art::FontBook> fonts;
    art::RigBook rigs;
};
Resources loadResources(const art::fs::path& library);  // estilos y fuentes incluidas

// Escenas ya dibujadas: al escribir un texto o retocar un panel no se repite el
// render. Lo usa un solo hilo a la vez.
class RenderCache {
public:
    explicit RenderCache(size_t maxBytes = size_t(200) << 20) : max_(maxBytes) {}
    const art::Image* find(uint64_t key);
    void put(uint64_t key, art::Image im);
    uint64_t sceneKey(const art::Scene& s);  // huella del contenido; no se repite el cálculo si no ha cambiado
    int hits = 0;
private:
    std::vector<std::pair<art::Scene, uint64_t>> scenes_;   // copias baratas: comparten los elementos
    struct Item { uint64_t key; art::Image im; };
    std::vector<Item> items_;               // el último usado, al final
    size_t max_, used_ = 0;
};
struct ComposeOptions {
    std::shared_ptr<RenderCache> cache;     // opcional
    double dpi = 300;
    int samples = 3, threads = 0;
    bool draft = false;                     // imagen rápida para la pantalla
    bool bleed = true;                      // incluir la franja de sangrado
    std::function<bool()> cancelled;        // se consulta a menudo; devuelve una imagen vacía
};
art::Image composePage(const Comic& c, size_t page, const Resources& res, const ComposeOptions& o);
// Contorno final en milímetros, con esquinas curvas o trazo natural.
std::vector<Vec2> outline(const Panel& p);

// Líneas de construcción del panel, en milímetros de página. Vacío si es definitivo.
std::vector<Shape> guideShapes(const Comic& c, const Panel& p);
// El panel se ve en blanco y negro: sus textos, bordes y retoques también.
bool monochrome(const Comic& c, const Panel& p, const StyleMap& styles);
art::Color toGray(art::Color c);
// Capa que se dibuja en la fase actual del panel.
bool shown(const Panel& p, const Layer& l);
// Líneas de acción de un panel, en milímetros de página.
std::vector<Shape> effectShapes(const Panel& p);

using Progress = std::function<bool(size_t done, size_t total)>;  // falso = cancelar
// Página en vectores. Los paneles con sombreado continuo (bands = 0) no tienen
// zonas planas: van como imagen a "rasterDpi"; rasterPanels cuenta cuántos.
art::PdfCanvas vectorPage(const Comic& c, size_t page, const Resources& res, double bleed, double rasterDpi, int* rasterPanels = nullptr);
bool exportPdf(const Comic& c, const Resources& res, const art::fs::path& file, double dpi, bool bleed, const Progress& progress = {});
bool exportVectorPdf(const Comic& c, const Resources& res, const art::fs::path& file, bool bleed, const Progress& progress = {}, int* rasterPanels = nullptr);
bool exportCbz(const Comic& c, const Resources& res, const art::fs::path& file, double dpi, const Progress& progress = {});
}  // namespace comic
