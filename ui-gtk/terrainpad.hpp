// Editor de terreno: se dibuja desde arriba, punto a punto, y se ve al lado cómo queda en el panel.
#pragma once
#include <gtk/gtk.h>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include "artcore/plan.hpp"
#include "artcore/render.hpp"
#include "landedit.hpp"
#include "planview.hpp"
#include "worker.hpp"
class TerrainPad {
public:
    struct Start {
        GtkWindow* parent = nullptr;
        art::Terrain land;
        bool fresh = false;                              // la escena no tenía terreno
        std::shared_ptr<const art::Plan> scene;          // lo que hay encima, de referencia
        PlanEye eye;
        double aspect = 1;                               // del panel
        std::vector<std::string> old;                    // suelos de antes, que se pueden quitar
        std::function<void(const art::Terrain&, bool dropOld)> apply;
        // Se llama desde otro hilo.
        std::function<std::optional<art::Image>(const art::Terrain&, bool dropOld, int w, int h, const std::function<bool()>& cancelled)> preview;
    };
    static void open(Start s);                           // se borra sola al cerrarse
    ~TerrainPad();
private:
    explicit TerrainPad(Start s);
    using Tool = comic::LandEdit::Tool;
    void draw(cairo_t* cr, int w, int h);
    void drawLand(cairo_t* cr, const PlanFrame& f) const;
    PlanFrame frame() const;
    double reach() const { return 9 / frame().scale(); }
    void showAll();
    void pick(Tool t);
    void changed(bool rebuild);                          // después de cualquier cosa: redibuja y vuelve a pedir la vista previa
    void refreshPreview();
    void rebuild();                                      // propiedades y lista
    void hint();
    void useMaterial(const std::string& key);
    void edit(const char* key, const std::function<void(art::LandItem&)>& f);
    bool key(guint k, GdkModifierType m);
    bool apply();
    bool dropOld() const { return !drop_ || gtk_check_button_get_active(GTK_CHECK_BUTTON(drop_)); }
    std::string state() const;
    void close();                                        // pregunta si hay cambios sin aplicar
    Start start_;
    comic::LandEdit pad_;
    art::LandItem like_[5];                              // cómo será lo próximo, por herramienta
    std::string saved_, message_;
    GtkWidget *win_ = nullptr, *area_ = nullptr, *image_ = nullptr, *props_ = nullptr, *list_ = nullptr, *hint_ = nullptr, *drop_ = nullptr, *title_ = nullptr;
    GtkWidget *undo_ = nullptr, *redo_ = nullptr;
    GtkWidget* tools_[5] = {};
    std::vector<std::pair<std::string, GtkWidget*>> swatches_;
    art::Point2 center_, startCenter_;
    double metres_ = 40, startX_ = 0, startY_ = 0, mouseX_ = 0, mouseY_ = 0, lastX_ = -99, lastY_ = -99;
    guint32 lastTime_ = 0;
    bool building_ = false, panning_ = false, framed_ = false, alive_ = true;
    std::unique_ptr<Worker<art::Image>> worker_;
};
