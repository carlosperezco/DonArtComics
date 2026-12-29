// Modelo del cómic: documento, páginas y paneles. Sin interfaz.
// Coordenadas de página en milímetros, origen en la esquina superior izquierda
// del corte final, Y hacia abajo. El sangrado queda en coordenadas negativas.
#pragma once
#include <map>
#include <memory>
#include "artcore/body.hpp"
#include "artcore/construction.hpp"
#include "artcore/project.hpp"
#include "artcore/render.hpp"
#include "picture.hpp"
#include "sketch.hpp"
#include "text.hpp"
namespace comic {

struct PageFormat {
    std::string name = "Cómic estadounidense";
    double width = 168.275, height = 260.35;  // 6,625 x 10,25 pulgadas
    double bleed = 3.2, margin = 10, gutter = 4;
    bool valid() const;
};
const std::vector<PageFormat>& formatPresets();
art::Json formatToJson(const PageFormat& f);
PageFormat formatFromJson(const art::Json& j);

enum class LineType : uint8_t { Straight, Natural, Curved };
struct Border {
    bool visible = true;
    LineType line = LineType::Straight;
    double width = 0.6, corner = 5, feather = 0;  // mm; feather difumina la escena
    art::Color color{20, 18, 24};
};
// Líneas de acción dibujadas sobre la escena del panel.
struct Effect {
    enum class Type : uint8_t { None, Focus, Speed } type = Type::None;  // hacia un punto | paralelas
    double x = 0.5, y = 0.5;        // punto de atención, en fracción del panel
    double clear = 0.55;            // zona libre alrededor de ese punto, 0..1
    double angle = 0;               // grados, solo en las paralelas
    double density = 0.5, width = 0.6;  // cantidad 0..1 y grosor máximo en mm
    art::Color color{255, 255, 255};
};
// Fase del dibujo. Cambiarla no toca la escena ni el estilo: siempre se puede
// volver atrás o pasar a la versión definitiva.
enum class Stage : uint8_t { Final, Guided, Sketch, Blocks };  // definitiva | con guías | boceto a lápiz | solo construcción
struct Draft {
    Stage stage = Stage::Final;
    art::Method method = art::Method::Loomis;
    art::Color color{30, 104, 190};  // lápiz azul
    double width = 0.35;             // mm
    bool step = false;               // paso de una página de proceso: los cambios de todo el cómic no lo tocan
    bool usesGuides() const { return stage != Stage::Final; }
};
constexpr uint32_t kNoScene = UINT32_MAX;       // panel en blanco
struct Panel {
    std::vector<Vec2> points;       // contorno; en elipses, las 4 esquinas de su caja
    bool ellipse = false;
    Border border;
    uint32_t scene = kNoScene;      // varios paneles pueden compartir escena
    bool blank() const { return scene == kNoScene; }
    Effect effect;
    Draft draft;
    Sketch sketch;                  // dibujo a mano y retoque, encima de todo lo demás
    art::Camera camera;             // propia de cada panel
    art::Vec3 target;               // punto alrededor del que gira la cámara
    std::string style;              // vacío = el del cómic
    Rect box() const;
    void setBox(const Rect& r);     // escala el contorno
    bool contains(Vec2 p) const;
    static Panel rectangle(const Rect& r);
    static Panel oval(const Rect& r);
    static Panel triangle(const Rect& r);
};
enum class Role : uint8_t { Cover, Inner, Back };
struct Page {
    Role role = Role::Inner;
    std::vector<Panel> panels;      // orden de lectura y de superposición
    std::vector<Picture> pictures;  // entre los paneles y los textos, o detrás de todo
    std::vector<Text> texts;        // siempre por encima de los paneles
};
struct Merge { int row, col, rows, cols; };

struct Comic {
    art::Project project;           // título, autor y escenas
    PageFormat format;
    std::string style = "linea-clara";
    std::vector<Page> pages;
    Assets assets;                  // imágenes incluidas en el archivo

    static Comic create(const PageFormat& f);          // portada, una página, contraportada
    Rect fullPage() const;                             // incluye el sangrado
    std::vector<Rect> grid(int rows, int cols, const std::vector<Merge>& merges = {}) const;
    // Reubica los paneles existentes en orden, crea en blanco los que falten y
    // quita los que sobren. Devuelve cuántos quitó.
    int applyGrid(size_t page, const std::vector<Rect>& cells);
    size_t addPage(int rows, int cols);                // antes de la contraportada
    void removePage(size_t page);
    size_t addPanel(size_t page, Panel shape);         // en blanco, con el borde del anterior
    // Escena de un panel: nueva y vacía, una existente (los cambios se ven en
    // todos los paneles que la usan) o una copia independiente.
    // Incluye un archivo PNG o JPEG y devuelve su nombre; si ya estaba, lo reutiliza.
    std::string addAsset(std::string bytes);
    // Coloca la imagen centrada en "area" sin superarla ni deformarla.
    Picture placePicture(const std::string& asset, const Rect& area) const;
    double resolution(const Picture& p) const;         // ppp reales al tamaño impreso
    void newScene(size_t page, size_t panel);
    void useScene(size_t page, size_t panel, uint32_t scene);
    void copyScene(size_t page, size_t panel, uint32_t scene);
    void clearScene(size_t page, size_t panel) { pages.at(page).panels.at(panel).scene = kNoScene; }
    void detachScene(size_t page, size_t panel);       // la suya pasa a ser una copia
    void mergePanels(size_t page, size_t a, size_t b); // conserva a
    void setFormat(const PageFormat& f);               // adapta todas las páginas
    int sceneUsers(uint32_t scene) const;
    // Personajes con cuerpo editable del cómic, sin repetir.
    struct Person { std::string key, name; std::shared_ptr<const art::Body> body; int scenes = 0; };
    std::vector<Person> people() const;
    // Cambia el cuerpo de un personaje en todas las escenas donde sale, sin tocar sus poses.
    void changePerson(const std::string& key, const art::Body& body);
    // Este elemento pasa a ser otro personaje, independiente del original.
    void splitPerson(uint32_t scene, art::Id root);
    // Coloca otra vez a un personaje del cómic, con su aspecto actual.
    art::Id placePerson(const std::string& key, uint32_t scene, const Panel& view);
    // Pasa a definitivos todos los paneles que estén en boceto. Devuelve cuántos.
    int setStage(Stage stage);      // en todos los paneles, salvo las páginas de proceso; devuelve cuántos cambian
    int finish();
    // Página nueva con el proceso de un panel: construcción, boceto, línea y definitiva.
    size_t addProcessPage(size_t page, size_t panel);
    int dropUnusedScenes();                            // devuelve cuántas quitó
};
// Huella de lo que se ve en un panel: escena y cámara. 0 si está en blanco.
uint64_t sceneKey(const Comic& c, const Panel& p);
// La escena o la cámara han cambiado desde que se revisó el dibujo a mano.
bool needsReview(const Comic& c, const Panel& p);
// Añade un trazo a una capa; prepara el dibujo si es el primero.
void addStroke(const Comic& c, Panel& p, size_t layer, Stroke s);
void save(const Comic& c, const art::fs::path& file);
Comic load(const art::fs::path& file);
// Los cómics guardados antes de la etapa 4.13 no dicen cómo cae cada peinado: se completa por su nombre. Devuelve cuántos.
int completeHair(Comic& c, const art::Library& lib);
Comic fromRecipe(const art::Library& lib, const art::Json& recipe, const art::FontBook& fonts);

// Deshacer y rehacer por instantáneas.
// Añade un elemento de la biblioteca donde se vea y sin atravesar a los demás.
bool frameRoom(const art::Scene& s, art::Id id, Panel& view);              // la cámara mira la habitación entera
art::Id placeAsset(const art::Library& lib, art::Scene& s, const std::string& ref, const Panel& view);

// Pone un elemento en la mano de un personaje. Lo alargado queda empuñado; lo
// demás conserva su orientación.
void placeInHand(art::Scene& s, art::Id unit, art::Id person, bool right);

class History {
public:
    void push(const Comic& before);
    bool undo(Comic& c);
    bool redo(Comic& c);
    void clear() { undo_.clear(); redo_.clear(); }
    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }
private:
    std::vector<std::shared_ptr<const Comic>> undo_, redo_;
};
}  // namespace comic
