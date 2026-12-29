// Ventana principal. Solo interfaz: todo cálculo está en model/ y core/.
#pragma once
#include <array>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include "app.hpp"
#include "rescue.hpp"
#include "artcore/building.hpp"
#include "artcore/plan.hpp"
#include "planview.hpp"
#include "wardrobe.hpp"
#include "shelf.hpp"
#include "thumbs.hpp"
#include "worker.hpp"
// Copias de rescate del trabajo sin guardar.
class Window {
public:
    Window(GtkApplication* app, art::fs::path library);
    ~Window();
    void open(const art::fs::path& file);
    void present() { gtk_window_present(GTK_WINDOW(win_)); }

private:
    enum Kind { Main, Top, Front, Side };
    enum class Drag { None, MovePanel, ResizePanel, MoveText, ResizeText, MoveTail, MovePicture, ResizePicture, Orbit, Pan, MoveNode, TurnNode, ReachNode, HipsNode, SlideNode, MoveCamera, MoveTarget, Scroll, PanPlan };
    struct View {
        Window* w = nullptr;
        Kind kind = Main;
        GtkWidget* area = nullptr;
        cairo_surface_t* image = nullptr;
        Drag drag = Drag::None;
        double startX = 0, startY = 0, lastX = 0, lastY = 0, mouseX = 0, mouseY = 0;
        bool moved = false;
        art::Id pressed = 0;            // pieza bajo el ratón al pulsar
        art::Vec3 aim;                  // adónde se quiere llevar la mano o el pie
        bool aiming = false;
        bool rotate = false;            // Alt: girar en vez de estirar la cadena
        bool drill = false;             // un clic sin mover elige la pieza
        int corner = 0;
    };
    // Construcción
    void buildMenu(GtkApplication* app);
    void buildContent();
    void changeLanguage(const std::string& code);
    std::string nextLanguage_;
    void buildViews(GtkWidget* right);
    GtkWidget* propertyColumn();
    void action(const char* name, std::function<void()> f, const char* accel = nullptr);
    void actionText(const char* name, std::function<void(std::string)> f, const char* state = nullptr);   // state: opción marcada en el menú
    void rebuildProperties();
    void rebuildPages();
    void updateTitle();
    // Propiedades
    void heading(const char* text);
    GtkWidget* row(const char* label, GtkWidget* w);
    void spin(const char* label, double v, double lo, double hi, double step, int digits, std::function<void(double)> f);
    void check(const char* label, bool v, std::function<void(bool)> f, bool rebuild = false);
    GtkWidget* choice(const char* label, const std::vector<std::string>& items, int sel, std::function<void(int)> f);
    void button(const char* label, std::function<void()> f);
    void color(const char* label, art::Color c, std::function<void(art::Color)> f);
    void pageProperties();
    void panelProperties();
    // Dibujo a mano
    struct Tool { const char* name; comic::Stroke::Kind kind; double width, opacity, thin; };
    void enterSketch();
    void fitPanel();
    void leaveSketch();
    void sketchProperties();
    bool sketchKey(unsigned k);
    void drawSketch(View& v, cairo_t* cr);
    bool penDown(View& v, GtkEventController* c, double x, double y, unsigned button);
    void penMove(View& v, GtkEventController* c, double x, double y);
    void penUp();
    void pickColor(View& v, double x, double y);
    void findReviews();                                     // paneles de la página con retoques por revisar
    void markReviewed();
    void nextReview();
    void processPage();                                     // construcción, boceto, línea y definitiva
    void sceneProperties();
    void placeProperties();                                 // posición y giro, arriba a la derecha
    void updatePlace();                                     // sus números, mientras se arrastra
    // Lo que dice cada archivo de la biblioteca, leído una sola vez.
    struct Entry { std::string ref, name, group, rig; };
    const std::vector<Entry>& catalog(const std::string& category);
    std::map<std::string, std::vector<Entry>> catalog_;
    std::vector<std::pair<std::string, std::map<std::string, double>>> types_;   // tipos de cuerpo
    void libraryChanged(const std::string& category);
    // Biblioteca con vista previa (shelf.cpp). Es otra Window con su propia escena de prueba:
    // así sirven los mismos controles, la misma cámara y el mismo dibujo.
    struct Shelf;
    Window(Window& owner, comic::Section section);
    void openShelf(comic::Section s);
    void closeShelf();
    void shelfButtons();                                    // en la escena: un botón por sección
    void shelfProperties();
    void showSection(comic::Section s);
    void readShelf();                                       // vuelve a leer la biblioteca
    void fillShelf();                                       // miniaturas que cumplen el filtro
    void pickItem(const std::string& ref);
    void fitBench();                                        // la escena de prueba ocupa toda la vista
    void refreshPad(bool seek);                             // plano de «Dónde va»; seek: buscarle sitio
    void insertItem(bool close);
    bool isLand(art::Id id) const { const art::Node* n = look().find(id); return n && n->building && n->building->kind == "terreno"; }
    void openTerrain();                                     // editor de terreno, sobre la escena de esta ventana
    void objectControls();                                  // colores de un objeto corriente
    void textProperties();
    void pictureProperties();
    void addPicture();
    void startScene(int how, int from);   // 0 nueva, 1 usar, 2 copiar, 3 en blanco
    void sceneMenu(double x, double y);
    std::vector<std::string> sceneNames() const;
    void note(const std::string& text);
    void addText(const std::string& kind);
    void refit();
    // Documento
    void edit(const char* key, const std::function<void()>& f);
    void guarded(const std::function<void()>& f);
    void changed(bool quick = false);
    void reload();
    void newComic();
    void setDocument(comic::Comic c, art::fs::path file);
    void ifSaved(std::function<void()> next);
    void save(bool as, std::function<void()> next = {});
    void chooseFile(bool saving, const char* title, const std::string& name, std::function<void(art::fs::path)> f, std::vector<const char*> kinds = {});
    void exportTo(const std::string& what);
    void insertAsset(const std::string& ref);
    void addShape(const std::string& shape);
    void message(const std::string& s);
    comic::PageFormat defaultFormat() const;
    void saveDefaultFormat();
    // Dibujo y ratón
    void refresh(bool quick);
    void refreshPlan();
    void queuePlans();
    PlanFrame planFrame(Kind k);
    void movePlanCenter(Kind k, const art::Point2& c);
    void fitPlan(art::Id group);                            // 0: todo
    void draw(View& v, cairo_t* cr, int w, int h);
    void dragBegin(View& v, double x, double y, unsigned button, GdkModifierType mods);
    void dragUpdate(View& v, double x, double y);
    void dragEnd(View& v, GdkModifierType mods);
    const art::Rig* rig(art::Id id) { return id ? art::rigOf(look(), look().unitOf(id), res_.rigs) : nullptr; }
    art::Id heldBy(art::Id id);
    art::Id carrier(art::Id id);
    void sitAt(const art::Camera& cam, int w, int h, double x, double y);
    void joinAt(const art::Camera& cam, int w, int h, double x, double y, bool stay);
    std::string ownerName(art::Id unit);
    art::Id whole(art::Id id);                              // de una pieza calculada, su edificio
    art::Id selectable(art::Id id);
    void changeBuilding(const std::function<void(art::Building&)>& f);
    void buildingControls();
    void creatureControls();
    void unitControls();                                    // unir, soltar y tamaño del conjunto
    Drag grabPiece(bool rotate);                           // qué hace arrastrar node_
    void dragPiece(View& v, const art::Camera& cam, int w, int h, double x0, double y0, double x1, double y1);
    void poseControls();
    void bodyControls();                                    // editor del personaje elegido
    void markControls(const art::Body& b);                  // tatuajes, cicatrices y pintura
    void libraryChoice(const char* label, const char* category, std::function<void(const art::Json&)> add);
    void hairControls(const art::Body& b);
    void clothesControls(const art::Body& b);
    GtkWidget* colorButton(art::Color c, std::function<void(art::Color)> f);
    const comic::Wardrobe& wardrobe();
    std::unique_ptr<comic::Wardrobe> wardrobe_;   // se lee al abrir el primer personaje
    std::string clothesGroup_;
    std::array<const void*, 4> shown_{};         // de qué son las propiedades a la vista
    art::Id shownNode_ = 0;
    void keepScroll();
    void typeControl(const art::Body& b);
    std::string poseGroup_;                       // último grupo de poses elegido
    void changeBody(const std::function<void(art::Body&)>& f);
    void slider(const char* label, double v, double lo, double hi, double step, int digits, std::function<void(double)> f);
    void section(const std::string& title, const std::function<void()>& fill);   // apartado plegable
    void turnNode(const art::Camera& cam, int w, int h, double x0, double y0, double x1, double y1);
    void releaseFocus();
    void doubleClick(double x, double y);
    void scroll(View& v, double dy);
    bool key(unsigned k);
    void select(int panel);
    void selectText(int i);
    void selectPicture(int i);
    void enterScene();
    void leaveScene();
    // Estado consultado a menudo
    comic::Page& page() { return comic_.pages[page_]; }
    comic::Panel* panel() { return panel_ >= 0 && panel_ < int(page().panels.size()) ? &page().panels[size_t(panel_)] : nullptr; }
    comic::Text* text() { return !inScene_ && text_ >= 0 && text_ < int(page().texts.size()) ? &page().texts[size_t(text_)] : nullptr; }
    comic::Picture* picture() { return !inScene_ && picture_ >= 0 && picture_ < int(page().pictures.size()) ? &page().pictures[size_t(picture_)] : nullptr; }
    art::Scene& scene() { return comic_.project.scenes[panel()->scene]; }
    const art::Scene& look() const { return comic_.project.scenes[page_ < comic_.pages.size() ? comic_.pages[page_].panels[size_t(panel_)].scene : 0]; }   // solo leer: no separa la copia
    comic::Vec2 toPage(double x, double y) const { return {(x - ox_) / scale_, (y - oy_) / scale_}; }
    void fitPage();
    comic::Rect frame(int w, int h);                       // panel dentro de la vista central
    art::Camera sideCamera(Kind k);
    bool isPiece(art::Id id);                              // pieza de un conjunto articulado

    art::Library lib_;
    comic::Resources res_;
    comic::Comic comic_;
    comic::History history_;
    art::fs::path file_;
    bool dirty_ = false, inScene_ = false, building_ = false, limits_ = true, fit_ = true, closing_ = false, openOnRelease_ = false;
    size_t page_ = 0;
    int panel_ = -1, other_ = -1, text_ = -1, picture_ = -1;
    art::Id node_ = 0;
    art::Id sitting_ = 0;                                   // persona que espera el clic en un asiento
    art::Id joining_ = 0;                                   // conjunto que espera el clic que lo une
    double scale_ = 1, ox_ = 0, oy_ = 0, sideHeight_ = 9;
    std::vector<size_t> carried_, carriedPictures_;        // textos e imágenes que acompañan al panel que se mueve
    std::vector<comic::Vec2> polygon_;
    bool drawing_ = false;
    // Dibujo a mano
    std::array<Tool, 5> tools_{{{"Lápiz", comic::Stroke::Kind::Line, 0.5, 0.8, 0.35}, {"Tinta", comic::Stroke::Kind::Line, 0.9, 1, 0.12},
                                {"Rotulador", comic::Stroke::Kind::Line, 5, 0.45, 1}, {"Relleno", comic::Stroke::Kind::Area, 1, 1, 1},
                                {"Goma", comic::Stroke::Kind::Erase, 5, 1, 0.4}}};
    bool sketching_ = false, picking_ = false, sketchFit_ = false, taper_ = true;
    int tool_ = 1;
    size_t layer_ = 0;
    double smooth_ = 0.4;
    art::Color ink_{20, 18, 24};
    std::string device_;
    std::optional<comic::Pen> pen_;
    comic::Stroke::Kind penKind_ = comic::Stroke::Kind::Line;
    std::vector<std::pair<comic::Stroke, size_t>> pending_; // trazos que la imagen de pantalla aún no tiene
    size_t shots_ = 0;
    std::shared_ptr<comic::RenderCache> cache_ = std::make_shared<comic::RenderCache>();
    std::set<size_t> review_;
    std::string lastEdit_;
    std::set<std::string> open_;                            // apartados desplegados
    gint64 lastEditTime_ = 0;
    guint fineTimer_ = 0;
    GtkWidget *win_ = nullptr, *props_ = nullptr, *pages_ = nullptr, *pageScroll_ = nullptr, *views_ = nullptr, *status_ = nullptr;
    View view_[4];
    // Plano de las vistas de la derecha
    std::shared_ptr<const art::Plan> plan_;
    art::Vec3 planCenter_;
    uint32_t planScene_ = UINT32_MAX;
    bool planWait_ = false;                                 // la primera vez, después del dibujo principal
    std::set<size_t> visited_;                              // páginas ya dibujadas alguna vez
    unsigned epoch_ = 0;                                    // cambia al pasar de una escena o página a otra
    double coarse_ = 2;                                     // reducción de las imágenes de un movimiento
    GtkWidget *place_ = nullptr, *pagesTitle_ = nullptr;
    std::array<GtkWidget*, 6> placeSpin_{};
    std::shared_ptr<art::Vec3> placeEuler_;
    std::unique_ptr<Worker<art::Image>> worker_;
    std::unique_ptr<Worker<std::shared_ptr<const art::Plan>>> planner_;
    std::thread export_;
    std::atomic<bool> exporting_{false}, cancelExport_{false};
    // Copia de rescate
    void touch() { dirty_ = true; ++edits_; }
    void rescue();
    void forgetRescue();
    void offerRescue();
    const std::string rescueId_ = comic::rescueId();
    size_t edits_ = 0, rescued_ = 0;
    guint rescueTimer_ = 0, offerTimer_ = 0;
    std::shared_ptr<Shelf> shelf_;                          // solo en la ventana de biblioteca
    Window* shelfWindow_ = nullptr;                         // la que ha abierto esta, si sigue abierta
    std::unique_ptr<Thumbs> thumbs_;
    comic::Section lastSection_ = comic::Section::People;
    std::set<art::fs::path> later_;
    std::thread rescuer_;
    std::atomic<bool> rescuing_{false};
};
