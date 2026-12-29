#include "window.hpp"
#include "widgets.hpp"
#include "artcore/seat.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <utility>
#include "artcore/creature.hpp"
#include "artcore/building.hpp"
using art::Vec3;
using comic::Panel;
using comic::Rect;
namespace {
art::fs::path userFonts() { return userLibrary() / "fonts"; }
art::Id topOf(const art::Scene& s, art::Id id) {
    for (const art::Node* n = s.find(id); n; n = s.find(n->parent)) id = n->id;
    return id;
}
const char* kHintPage = "Clic: seleccionar panel, texto o imagen · arrastrar: mover · esquinas: tamaño · doble clic: abrir la escena · rueda: zoom";
const char* kHintScene = "Arrastrar: girar la cámara · botón derecho: desplazar · rueda: acercar · clic en un personaje: elegirlo · Esc: volver";
const char* kHintNode = "Arrastra una mano o un pie y el resto lo sigue · cabeza, torso, codos y rodillas giran · en las vistas de la derecha se mueve el conjunto";
const char* kHintObject = "En las vistas de la derecha, arrastra para mover · Ctrl + clic: elegir una pieza suelta";
const char* kHintHeld = "Arrástralo para moverlo · Alt + arrastrar: girarlo · Ctrl + clic: elegir una pieza suelta";
const char* kHintOpening = "Puerta o ventana elegida: a la izquierda puedes abrirla · otro clic: elegir el edificio entero";
const char* kHintJoin = "Haz clic en la pieza a la que quieres unirlo; irá a ese punto · Mayús + clic: unirlo sin moverlo · Esc: cancelar";
const char* kHintSketch = "Dibuja sobre el panel · Mayús: recta · Ctrl + clic: tomar un color · rueda: zoom · botón derecho: desplazar · Ctrl+Z: deshacer · Esc: terminar";
const char* kHintPiece = "Arrastra la pieza para cambiar la pose · Alt + arrastrar: girar solo esa pieza · Ctrl+Z: deshacer";
}  // namespace

Window::Window(GtkApplication* app, art::fs::path library) : lib_(library, userLibrary()), res_(comic::loadResources(library)), comic_(comic::Comic::create(defaultFormat())) {
    try { res_.rigs = lib_.loadRigs(); } catch (const std::exception& e) { g_warning("%s", e.what()); }
    std::error_code ec;
    if (art::fs::is_directory(userFonts(), ec)) res_.fonts->addFolder(userFonts());
    page_ = 1;
    win_ = gtk_application_window_new(app);
    gtk_window_set_default_size(GTK_WINDOW(win_), 1360, 820);
    gtk_icon_theme_add_search_path(gtk_icon_theme_get_for_display(gtk_widget_get_display(win_)), art::pathToUtf8(library / "icons").c_str());
    gtk_window_set_icon_name(GTK_WINDOW(win_), kAppDir);
    buildContent();
    GtkEventController* keys = gtk_event_controller_key_new();
    g_signal_connect(keys, "key-pressed", G_CALLBACK(+[](GtkEventControllerKey*, guint k, guint, GdkModifierType m, gpointer p) -> gboolean {
        return !(m & (GDK_CONTROL_MASK | GDK_ALT_MASK)) && static_cast<Window*>(p)->key(k);
    }), this);
    gtk_widget_add_controller(win_, keys);
    g_signal_connect(win_, "close-request", G_CALLBACK(+[](GtkWindow*, gpointer p) -> gboolean {
        auto* w = static_cast<Window*>(p);
        if (w->closing_ || !w->dirty_) { w->releaseFocus(); return FALSE; }
        w->ifSaved([w] {
            w->closing_ = true;
            // Aplazado: el diálogo todavía usa la ventana en este momento.
            g_idle_add([](gpointer q) -> gboolean { gtk_window_close(GTK_WINDOW(q)); return G_SOURCE_REMOVE; }, w->win_);
        });
        return TRUE;
    }), this);
    g_object_set_data_full(G_OBJECT(win_), "window", this, [](gpointer p) { delete static_cast<Window*>(p); });
    worker_ = std::make_unique<Worker<art::Image>>();
    planner_ = std::make_unique<Worker<std::shared_ptr<const art::Plan>>>();
    reload();
    message(tr(kHintPage));
    rescueTimer_ = g_timeout_add_seconds(20, [](gpointer p) -> gboolean { static_cast<Window*>(p)->rescue(); return G_SOURCE_CONTINUE; }, this);
    offerTimer_ = g_timeout_add(400, [](gpointer p) -> gboolean { auto* w = static_cast<Window*>(p); w->offerTimer_ = 0; w->offerRescue(); return G_SOURCE_REMOVE; }, this);
}
void Window::buildContent() {
    GtkApplication* app = gtk_window_get_application(GTK_WINDOW(win_));
    GtkWidget* root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    GtkWidget* outer = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
    GtkWidget* inner = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
    GtkWidget* left = propertyColumn();
    GtkWidget* right = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_widget_set_size_request(right, 430, -1);          // el mismo ancho con y sin algo elegido: el dibujo no se recoloca
    buildViews(right);
    gtk_paned_set_start_child(GTK_PANED(outer), left);
    gtk_paned_set_resize_start_child(GTK_PANED(outer), FALSE);
    gtk_paned_set_shrink_start_child(GTK_PANED(outer), FALSE);
    gtk_paned_set_end_child(GTK_PANED(outer), inner);
    gtk_paned_set_start_child(GTK_PANED(inner), view_[Main].area);
    gtk_paned_set_end_child(GTK_PANED(inner), right);
    gtk_paned_set_resize_end_child(GTK_PANED(inner), FALSE);
    gtk_paned_set_shrink_end_child(GTK_PANED(inner), FALSE);
    gtk_widget_set_vexpand(outer, TRUE);
    status_ = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(status_), 0);
    gtk_label_set_ellipsize(GTK_LABEL(status_), PANGO_ELLIPSIZE_END);
    gtk_widget_set_margin_start(status_, 10); gtk_widget_set_margin_top(status_, 4); gtk_widget_set_margin_bottom(status_, 4);
    buildMenu(app);
    GMenuModel* bar = gtk_application_get_menubar(app);
    gtk_box_append(GTK_BOX(root), gtk_popover_menu_bar_new_from_model(bar));
    gtk_box_append(GTK_BOX(root), outer);
    gtk_box_append(GTK_BOX(root), status_);
    gtk_window_set_child(GTK_WINDOW(win_), root);
}
// El idioma cambia sin cerrar: se vuelve a crear lo que hay en la ventana; el cómic y lo elegido siguen igual.
void Window::changeLanguage(const std::string& code) {
    applyLanguage(code);
    guarded([&] { art::fs::create_directories(languageFile().parent_path()); art::writeFile(languageFile(), code); });
    const bool again = shelfWindow_ != nullptr;             // la biblioteca abierta también se rehace
    if (again) { shelfWindow_->releaseFocus(); gtk_window_destroy(GTK_WINDOW(shelfWindow_->win_)); }
    closeShelf();
    gtk_window_set_focus(GTK_WINDOW(win_), nullptr);
    pen_.reset();
    building_ = true;
    placeSpin_.fill(nullptr);
    gtk_window_set_child(GTK_WINDOW(win_), nullptr);
    for (View& v : view_) { if (v.image) cairo_surface_destroy(v.image); v = View{}; }
    buildContent();
    building_ = false;
    reload();
    message(tr(sketching_ ? kHintSketch : inScene_ ? kHintScene : kHintPage));
    if (again && panel()) openShelf(lastSection_);
}
// Columna con desplazamiento para los controles; "props_" es su contenido.
GtkWidget* Window::propertyColumn() {
    GtkWidget* left = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(left), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_size_request(left, 330, -1);
    props_ = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_set_margin_start(props_, 10); gtk_widget_set_margin_end(props_, 14);
    gtk_widget_set_margin_top(props_, 8); gtk_widget_set_margin_bottom(props_, 12);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(left), props_);
    // La rueda siempre desplaza el panel: se atiende antes de que llegue a los
    // controles, que si no cambiarían de valor por accidente.
    GtkEventController* wheel = gtk_event_controller_scroll_new(GTK_EVENT_CONTROLLER_SCROLL_VERTICAL);
    gtk_event_controller_set_propagation_phase(wheel, GTK_PHASE_CAPTURE);
    g_signal_connect(wheel, "scroll", G_CALLBACK(+[](GtkEventControllerScroll* c, double, double dy, gpointer box) -> gboolean {
        GtkAdjustment* a = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(box));
        const bool notch = gtk_event_controller_scroll_get_unit(c) == GDK_SCROLL_UNIT_WHEEL;
        gtk_adjustment_set_value(a, gtk_adjustment_get_value(a) + dy * (notch ? 60 : 1));
        return TRUE;
    }), left);
    gtk_widget_add_controller(left, wheel);
    return left;
}
// ---------------------------------------------------------------- copia de rescate
// Cada 20 segundos, si hay cambios sin guardar. En otro hilo: la ventana no espera.
void Window::rescue() {
    if (!dirty_ || rescued_ == edits_ || rescuing_) return;
    if (rescuer_.joinable()) rescuer_.join();
    rescued_ = edits_;
    rescuing_ = true;
    rescuer_ = std::thread([this, snap = comic_, from = file_, dir = rescueDir()] {
        try { comic::writeRescue(dir, rescueId_, snap, from); } catch (const std::exception& e) { g_warning(tr("copia de rescate: %s"), e.what()); }
        rescuing_ = false;
    });
}
void Window::forgetRescue() {
    if (rescuer_.joinable()) rescuer_.join();
    rescued_ = edits_;
    comic::dropRescue(rescueDir(), rescueId_);
}
void Window::offerRescue() {
    if (dirty_) return;
    std::vector<comic::Rescue> all = comic::findRescues(rescueDir(), rescueId_);
    all.erase(std::remove_if(all.begin(), all.end(), [&](const comic::Rescue& r) { return later_.count(r.copy) > 0; }), all.end());
    if (all.empty()) return;
    const comic::Rescue r = all.front();
    const std::string name = !r.title.empty() ? r.title : !r.original.empty() ? art::pathToUtf8(r.original.stem()) : tr("Sin título");
    std::string when;
    if (GDateTime* t = r.time ? g_date_time_new_from_unix_local(gint64(r.time)) : nullptr) { char* q = g_date_time_format(t, tr(" del %d/%m/%Y a las %H:%M")); when = q; g_free(q); g_date_time_unref(t); }
    GtkAlertDialog* d = gtk_alert_dialog_new("%s", tr("¿Recuperar el trabajo sin guardar?"));
    gtk_alert_dialog_set_detail(d, (std::string(kAppName) + tr(" se cerró sin guardar «") + name + tr("». Hay una copia de rescate") + when + tr(". Tu archivo no se ha tocado.")).c_str());
    const char* labels[] = {tr("Más tarde"), tr("Borrar la copia"), tr("Recuperar"), nullptr};
    gtk_alert_dialog_set_buttons(d, labels);
    gtk_alert_dialog_set_cancel_button(d, 0);
    gtk_alert_dialog_set_default_button(d, 2);
    using C = std::pair<Window*, comic::Rescue>;
    gtk_alert_dialog_choose(d, GTK_WINDOW(win_), nullptr, [](GObject* o, GAsyncResult* q, gpointer p) {
        const std::unique_ptr<C> c(static_cast<C*>(p));
        const int b = gtk_alert_dialog_choose_finish(GTK_ALERT_DIALOG(o), q, nullptr);
        Window* w = c->first;
        if (b == 2) w->guarded([&] {
            comic::Comic k = comic::load(c->second.copy);
            comic::completeHair(k, w->lib_);
            w->setDocument(std::move(k), c->second.original);
            w->touch();
            w->updateTitle();
            comic::writeRescue(rescueDir(), w->rescueId_, w->comic_, w->file_);      // la copia pasa a ser de esta ventana
            comic::dropRescue(c->second);
            w->message(tr("Trabajo recuperado. Guárdalo con Ctrl+S, o con «Guardar como» para no cambiar el archivo anterior."));
        });
        else {
            if (b == 1) comic::dropRescue(c->second); else w->later_.insert(c->second.copy);
            w->offerRescue();
        }
    }, new C{this, r});
    g_object_unref(d);
}
Window::~Window() {
    closeShelf();
    if (rescueTimer_) g_source_remove(rescueTimer_);
    if (offerTimer_) g_source_remove(offerTimer_);
    if (!shelf_) forgetRescue();
    cancelExport_ = true;
    if (export_.joinable()) export_.join();
    if (fineTimer_) g_source_remove(fineTimer_);
    worker_.reset();
    planner_.reset();
    while (g_idle_remove_by_data(this)) {}
    for (View& v : view_) if (v.image) cairo_surface_destroy(v.image);
}

// ---------------------------------------------------------------- menús
void Window::action(const char* name, std::function<void()> f, const char* accel) {
    GSimpleAction* a = g_simple_action_new(name, nullptr);
    using C = Call<std::function<void()>>;
    g_signal_connect_data(a, "activate", G_CALLBACK(+[](GSimpleAction*, GVariant*, gpointer p) { static_cast<C*>(p)->f(); }),
                          new C{[this, f = std::move(f)] { guarded(f); }}, [](gpointer p, GClosure*) { delete static_cast<C*>(p); }, GConnectFlags(0));
    g_action_map_add_action(G_ACTION_MAP(win_), G_ACTION(a));
    g_object_unref(a);
    if (accel) {
        const char* list[] = {accel, nullptr};
        gtk_application_set_accels_for_action(gtk_window_get_application(GTK_WINDOW(win_)), (std::string("win.") + name).c_str(), list);
    }
}
void Window::actionText(const char* name, std::function<void(std::string)> f, const char* state) {
    GSimpleAction* a = state ? g_simple_action_new_stateful(name, G_VARIANT_TYPE_STRING, g_variant_new_string(state)) : g_simple_action_new(name, G_VARIANT_TYPE_STRING);
    using C = Call<std::function<void(std::string)>>;
    g_signal_connect_data(a, "activate", G_CALLBACK(+[](GSimpleAction*, GVariant* v, gpointer p) { static_cast<C*>(p)->f(g_variant_get_string(v, nullptr)); }),
                          new C{[this, f = std::move(f)](std::string s) { guarded([&] { f(s); }); }},
                          [](gpointer p, GClosure*) { delete static_cast<C*>(p); }, GConnectFlags(0));
    g_action_map_add_action(G_ACTION_MAP(win_), G_ACTION(a));
    g_object_unref(a);
}
void Window::buildMenu(GtkApplication* app) {
    const auto needPanel = [this] { if (!panel()) throw std::runtime_error(tr("selecciona antes un panel")); };
    action("new", [this] { ifSaved([this] { newComic(); }); }, "<Control>n");
    action("open", [this] { ifSaved([this] { chooseFile(false, tr("Abrir cómic"), "", [this](art::fs::path p) { open(p); }, {"comic"}); }); }, "<Control>o");
    action("save", [this] { save(false); }, "<Control>s");
    action("save-as", [this] { save(true); }, "<Control><Shift>s");
    action("quit", [this] { gtk_window_close(GTK_WINDOW(win_)); }, "<Control>q");
    action("undo", [this] { if (history_.undo(comic_)) { touch(); lastEdit_.clear(); reload(); } }, "<Control>z");
    action("redo", [this] { if (history_.redo(comic_)) { touch(); lastEdit_.clear(); reload(); } }, "<Control><Shift>z");
    action("cancel-export", [this] { cancelExport_ = true; });
    actionText("export", [this](std::string s) { exportTo(s); });
    actionText("add-page", [this](std::string s) {
        const int r = s[0] - '0', c = s[2] - '0';
        edit("", [&] { page_ = comic_.addPage(r, c); });
        leaveScene(); select(-1); reload();
    });
    actionText("layout", [this](std::string s) {
        const auto cells = comic_.grid(s[0] - '0', s[2] - '0');
        int gone = 0;
        edit("", [&] { gone = comic_.applyGrid(page_, cells); });
        leaveScene(); select(-1); reload();
        if (gone) message(tr("Se quitaron ") + std::to_string(gone) + tr(" paneles que no cabían. Ctrl+Z los recupera."));
    });
    action("remove-page", [this] { edit("", [&] { comic_.removePage(page_); }); page_ = std::min(page_, comic_.pages.size() - 1); leaveScene(); select(-1); reload(); });
    actionText("add-panel", [this](std::string s) { addShape(s); });
    action("copy-scene", [this, needPanel] { needPanel(); edit("", [&] { comic_.detachScene(page_, size_t(panel_)); }); reload(); });
    action("merge", [this, needPanel] {
        needPanel();
        if (other_ < 0) throw std::runtime_error(tr("selecciona un panel y luego otro con Mayús + clic"));
        edit("", [&] { comic_.mergePanels(page_, size_t(panel_), size_t(other_)); });
        select(-1); reload();
    });
    action("raise", [this, needPanel] {
        needPanel();
        auto& ps = page().panels;
        if (size_t(panel_) + 1 >= ps.size()) return;
        edit("", [&] { std::swap(ps[size_t(panel_)], ps[size_t(panel_) + 1]); });
        ++panel_; reload();
    });
    action("finish", [this] {
        int n = 0;
        edit("", [&] { n = comic_.finish(); });
        reload();
        message(n ? tr("Paneles pasados a definitivos: ") + std::to_string(n) + tr(". Ctrl+Z los devuelve a boceto.") : tr("Todos los paneles son ya definitivos"));
    });
    action("process", [this, needPanel] { needPanel(); processPage(); });
    actionText("stage-all", [this](std::string v) {
        edit("", [&] { comic_.setStage(comic::Stage(v[0] - '0')); });
        reload();
    });
    action("sketch", [this, needPanel] { needPanel(); if (sketching_) leaveSketch(); else enterSketch(); }, "<Control>b");
    action("next-review", [this] { nextReview(); });
    actionText("add-text", [this](std::string s) { addText(s); });
    action("add-picture", [this] { addPicture(); });
    action("delete", [this] {
        if (picture()) {
            edit("", [&] { page().pictures.erase(page().pictures.begin() + picture_); });
            select(-1);
            reload();
            return;
        }
        if (text()) {
            edit("", [&] { page().texts.erase(page().texts.begin() + text_); });
            select(-1);
            reload();
            return;
        }
        if (inScene_) {
            if (!node_) return;
            edit("", [&] { scene().remove(whole(node_)); });     // las piezas de un edificio no se borran sueltas
            node_ = 0;
        } else if (panel()) {
            edit("", [&] { page().panels.erase(page().panels.begin() + panel_); });
            select(-1);
        }
        reload();
    });
    action("duplicate", [this] {
        if (picture()) {
            edit("", [&] {
                comic::Picture q = *picture();
                q.box.x += 6; q.box.y += 6;
                page().pictures.push_back(std::move(q));
            });
            selectPicture(int(page().pictures.size()) - 1);
            refresh(false);
            return;
        }
        if (text()) {
            edit("", [&] {
                comic::Text t = *text();
                t.box.x += 6; t.box.y += 6; t.tail.x += 6; t.tail.y += 6;
                page().texts.push_back(std::move(t));
            });
            selectText(int(page().texts.size()) - 1);
            refresh(false);
            return;
        }
        if (!inScene_ || !scene().find(node_)) throw std::runtime_error(tr("selecciona antes un elemento de la escena"));
        if (isLand(whole(node_))) throw std::runtime_error(tr("cada escena tiene un solo terreno: añade zonas en «Editar terreno…»"));
        edit("", [&] {
            node_ = whole(node_);
            const art::Id parent = scene().find(node_)->parent;
            node_ = scene().copySubtree(scene(), node_, parent);
            scene().find(node_)->local.pos.x += 0.6;
        });
        reload();
    }, "<Control>d");
    action("scene", [this, needPanel] {
        needPanel();
        if (panel()->blank()) sceneMenu(-1, -1); else enterScene();
    }, "<Control>e");
    action("new-scene", [this, needPanel] { needPanel(); startScene(0, 0); }, "<Control><Shift>e");
    actionText("use-scene", [this, needPanel](std::string v) { needPanel(); startScene(1, std::atoi(v.c_str())); });
    actionText("copy-from", [this, needPanel](std::string v) { needPanel(); startScene(2, std::atoi(v.c_str())); });
    action("choose-scene", [this, needPanel] { needPanel(); leaveScene(); sceneMenu(-1, -1); });
    action("clear-scene", [this, needPanel] { needPanel(); startScene(3, 0); });
    action("drop-scenes", [this] {
        int n = 0;
        edit("", [&] { n = comic_.dropUnusedScenes(); });
        reload();
        message(n ? std::to_string(n) + tr(" escenas eliminadas. Ctrl+Z las recupera.") : tr("No hay escenas sin usar"));
    });
    action("page-view", [this] { fit_ = true; leaveScene(); }, "<Control>0");
    actionText("insert", [this](std::string s) { insertAsset(s); });
    actionText("shelf", [this](std::string s) { openShelf(comic::Section(std::clamp(s[0] - '0', 0, int(comic::kSections) - 1))); });
    action("library", [this] { openShelf(lastSection_); }, "<Control>l");
    actionText("language", [this](std::string s) {
        // Aplazado: el menú que se ha pulsado también se vuelve a crear.
        nextLanguage_ = s;
        g_idle_add([](gpointer p) -> gboolean { auto* w = static_cast<Window*>(p); w->guarded([w] { w->changeLanguage(w->nextLanguage_); }); return G_SOURCE_REMOVE; }, this);
    }, chosenLanguage().c_str());
    action("about", [this] {
        gtk_show_about_dialog(GTK_WINDOW(win_), "program-name", kAppName, "version", DONART_VERSION, "logo-icon-name", kAppDir, "website", kAppSite, "website-label", "donatellatech.com/DonArtComics",
            "copyright", "© 2026 Carlos N. Perez Montenegro (Donatellatech)", "license-type", GTK_LICENSE_MIT_X11,
            "comments", (std::string(tr("Para que cualquiera pueda contar una historia.")) + "\n\n" + tr("Contacto:") + " " + kAppMail + "\n\n" + tr("Fuentes incluidas: Comic Neue y Bangers (licencia OFL).")).c_str(), nullptr);
    });
    action("terrain", [this, needPanel] { needPanel(); openTerrain(); }, "<Control>t");

    GMenu* bar = g_menu_new();
    const auto sub = [](GMenu* m, const char* label) { GMenu* s = g_menu_new(); g_menu_append_submenu(m, label, G_MENU_MODEL(s)); g_object_unref(s); return s; };
    const auto section = [](GMenu* m) { GMenu* s = g_menu_new(); g_menu_append_section(m, nullptr, G_MENU_MODEL(s)); g_object_unref(s); return s; };
    const auto target = [](GMenu* m, const char* label, const char* act, const std::string& v) {
        GMenuItem* i = g_menu_item_new(label, nullptr);
        g_menu_item_set_action_and_target(i, act, "s", v.c_str());
        g_menu_append_item(m, i);
        g_object_unref(i);
    };
    GMenu* file = sub(bar, tr("Archivo"));
    GMenu* s = section(file);
    g_menu_append(s, tr("Nuevo"), "win.new"); g_menu_append(s, tr("Abrir…"), "win.open");
    g_menu_append(s, tr("Guardar"), "win.save"); g_menu_append(s, tr("Guardar como…"), "win.save-as");
    s = section(file);
    GMenu* ex = sub(s, tr("Exportar"));
    target(ex, tr("PDF vectorial para imprenta, con sangrado…"), "win.export", "vec 000 1");
    target(ex, tr("PDF vectorial para pantalla…"), "win.export", "vec 000 0");
    target(ex, tr("PDF para imprenta, 300 ppp con sangrado…"), "win.export", "pdf 300 1");
    target(ex, tr("PDF para imprenta, 600 ppp con sangrado…"), "win.export", "pdf 600 1");
    target(ex, tr("PDF para pantalla, 150 ppp sin sangrado…"), "win.export", "pdf 150 0");
    target(ex, tr("CBZ, 200 ppp…"), "win.export", "cbz 200 0");
    g_menu_append(s, tr("Cancelar exportación"), "win.cancel-export");
    g_menu_append(section(file), tr("Salir"), "win.quit");
    GMenu* ed = sub(bar, tr("Editar"));
    s = section(ed);
    g_menu_append(s, tr("Deshacer"), "win.undo"); g_menu_append(s, tr("Rehacer"), "win.redo");
    s = section(ed);
    g_menu_append(s, tr("Duplicar"), "win.duplicate"); g_menu_append(s, tr("Eliminar selección"), "win.delete");
    GMenu* pg = sub(bar, tr("Página"));
    const std::pair<const char*, const char*> grids[] = {{tr("1 panel"), "1x1"}, {tr("3 filas × 1"), "3x1"}, {tr("1 × 3 columnas"), "1x3"},
                                                        {tr("2 filas × 2"), "2x2"}, {tr("2 filas × 3"), "2x3"}, {tr("3 filas × 2"), "3x2"}, {tr("3 filas × 3"), "3x3"}};
    GMenu* add = sub(pg, tr("Nueva página"));
    GMenu* lay = sub(pg, tr("Cambiar distribución"));
    for (const auto& [l, v] : grids) { target(add, l, "win.add-page", v); target(lay, l, "win.layout", v); }
    g_menu_append(pg, tr("Eliminar página"), "win.remove-page");
    GMenu* pn = sub(bar, tr("Panel"));
    GMenu* shapes = sub(pn, tr("Añadir panel en blanco"));
    for (const auto& [l, v] : {std::pair{tr("Rectángulo"), "rect"}, std::pair{tr("Círculo o elipse"), "oval"}, std::pair{tr("Triángulo"), "triangle"}, std::pair{tr("Forma libre por puntos"), "free"}})
        target(shapes, l, "win.add-panel", v);
    s = section(pn);
    g_menu_append(s, tr("Agrupar con el segundo panel"), "win.merge"); g_menu_append(s, tr("Traer adelante"), "win.raise");
    s = section(pn);
    g_menu_append(s, tr("Dibujar y retocar"), "win.sketch");
    g_menu_append(s, tr("Buscar el siguiente retoque por revisar"), "win.next-review");
    s = section(pn);
    g_menu_append(s, tr("Crear página con el proceso"), "win.process");
    GMenu* whole = sub(s, tr("Todo el cómic"));
    target(whole, tr("Ver como solo construcción"), "win.stage-all", "3");
    target(whole, tr("Ver como boceto a lápiz"), "win.stage-all", "2");
    target(whole, tr("Ver con guías"), "win.stage-all", "1");
    g_menu_append(whole, tr("Crear versión definitiva"), "win.finish");
    GMenu* se = sub(bar, tr("Escena"));
    s = section(se);
    g_menu_append(s, tr("Nueva escena en este panel"), "win.new-scene");
    g_menu_append(s, tr("Usar o copiar una existente…"), "win.choose-scene");
    g_menu_append(s, tr("Dejar el panel en blanco"), "win.clear-scene");
    s = section(se);
    g_menu_append(s, tr("Abrir escena"), "win.scene"); g_menu_append(s, tr("Independizar con una copia"), "win.copy-scene");
    g_menu_append(section(se), tr("Editor de terreno…"), "win.terrain");
    g_menu_append(section(se), tr("Eliminar escenas sin usar"), "win.drop-scenes");
    GMenu* tx = sub(bar, tr("Texto"));
    for (const auto& [l, v] : {std::pair{tr("Globo de diálogo"), "speech"}, std::pair{tr("Pensamiento"), "thought"}, std::pair{tr("Grito"), "shout"}, std::pair{tr("Susurro"), "whisper"},
                               std::pair{tr("Cartela de narración"), "caption"}, std::pair{tr("Onomatopeya"), "sound"}, std::pair{tr("Título"), "title"}})
        target(tx, l, "win.add-text", v);
    GMenu* in = sub(bar, tr("Insertar"));
    g_menu_append(in, tr("Biblioteca con vista previa…"), "win.library");
    g_menu_append(in, tr("Imagen o logo…"), "win.add-picture");
    // Un apartado por grupo ("group" en el archivo de cada elemento).
    for (const auto& [title, cat] : {std::pair{tr("Personajes"), "characters"}, std::pair{tr("Objetos"), "objects"}}) {
        std::map<std::string, std::vector<std::pair<std::string, std::string>>> groups;
        for (const Entry& e : catalog(cat)) groups[e.group.empty() ? "Otros" : e.group].push_back({tr(e.name), e.ref});
        GMenu* part = g_menu_new();
        g_menu_append_section(in, title, G_MENU_MODEL(part));
        g_object_unref(part);
        std::map<std::string, GMenu*> parts;             // "Interiores / Sala": un apartado dentro de otro
        for (auto& [name, items] : groups) {
            std::sort(items.begin(), items.end(), [](const auto& a, const auto& b) { return g_utf8_collate(a.first.c_str(), b.first.c_str()) < 0; });
            const size_t cut = name.find(" / ");
            GMenu* where = part;
            if (cut != std::string::npos) { GMenu*& p = parts[name.substr(0, cut)]; if (!p) p = sub(part, tr(name.substr(0, cut)).c_str()); where = p; }
            GMenu* m = sub(where, tr(name.substr(cut == std::string::npos ? 0 : cut + 3)).c_str());
            for (const auto& [label, ref] : items) target(m, label.c_str(), "win.insert", ref);
        }
    }
    g_menu_append(sub(bar, tr("Ver")), tr("Página completa"), "win.page-view");
    GMenu* help = sub(bar, tr("Ayuda"));
    g_menu_append(help, tr("Acerca de DonArt Comics Maker"), "win.about");
    GMenu* lang = sub(section(help), tr("Idioma"));
    target(lang, tr("El del sistema"), "win.language", "");
    for (const art::Language& l : art::languages()) target(lang, l.name, "win.language", l.code);
    gtk_application_set_menubar(app, G_MENU_MODEL(bar));
    g_object_unref(bar);
}

// ---------------------------------------------------------------- vistas
void Window::buildViews(GtkWidget* right) {
    GtkWidget* sc = gtk_scrolled_window_new();
    gtk_widget_set_size_request(sc, -1, 130);
    pageScroll_ = sc;
    pages_ = gtk_list_box_new();
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(sc), pages_);
    GtkWidget* t = gtk_label_new(tr("Páginas"));
    gtk_widget_add_css_class(t, "heading");
    gtk_box_append(GTK_BOX(right), t);
    gtk_box_append(GTK_BOX(right), sc);
    pagesTitle_ = t;
    place_ = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_widget_set_margin_start(place_, 8); gtk_widget_set_margin_end(place_, 8);
    gtk_widget_set_margin_top(place_, 6); gtk_widget_set_margin_bottom(place_, 4);
    gtk_widget_set_size_request(place_, -1, 176);       // mismo alto con y sin botones: los planos no se mueven
    gtk_box_append(GTK_BOX(right), place_);
    g_signal_connect(pages_, "row-selected", G_CALLBACK(+[](GtkListBox*, GtkListBoxRow* r, gpointer p) {
        auto* w = static_cast<Window*>(p);
        if (w->building_ || !r || size_t(gtk_list_box_row_get_index(r)) == w->page_) return;
        // Aplazado: al pasar de página se rehace esta lista, y GTK todavía está usando la fila pulsada.
        g_idle_add([](gpointer q) -> gboolean { 
            auto* v = static_cast<Window*>(q);
            if (GtkListBoxRow* now = gtk_list_box_get_selected_row(GTK_LIST_BOX(v->pages_))) v->page_ = size_t(gtk_list_box_row_get_index(now));
            v->leaveScene();
            v->select(-1);
            return G_SOURCE_REMOVE;
         }, w);
    }), this);
    views_ = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_vexpand(views_, TRUE);
    gtk_box_append(GTK_BOX(right), views_);
    const char* names[] = {"", tr("Superior"), tr("Frontal"), tr("Lateral")};
    for (int i = 0; i < 4; ++i) {
        View& v = view_[i];
        v.w = this; v.kind = Kind(i);
        v.area = gtk_drawing_area_new();
        gtk_widget_set_hexpand(v.area, TRUE); gtk_widget_set_vexpand(v.area, TRUE);
        gtk_widget_set_focusable(v.area, TRUE);  // al pulsar en ella, los campos de texto sueltan el foco
        gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(v.area), [](GtkDrawingArea*, cairo_t* cr, int w, int h, gpointer p) {
            auto* q = static_cast<View*>(p);
            q->w->draw(*q, cr, w, h);
        }, &v, nullptr);
        g_signal_connect(v.area, "resize", G_CALLBACK(+[](GtkDrawingArea*, int, int, gpointer p) {
            auto* q = static_cast<View*>(p);
            if (q->kind == Main && q->w->sketching_ && q->w->sketchFit_) q->w->fitPanel();
            if (q->kind == Main) q->w->refresh(false);      // los planos se dibujan solos a cualquier tamaño
        }), &v);
        if (i) {
            GtkWidget* l = gtk_label_new(names[i]);
            gtk_label_set_xalign(GTK_LABEL(l), 0);
            gtk_widget_set_margin_start(l, 6);
            gtk_box_append(GTK_BOX(views_), l);
            gtk_box_append(GTK_BOX(views_), v.area);
        }
        GtkGesture* d = gtk_gesture_drag_new();
        gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(d), 0);
        g_signal_connect(d, "drag-begin", G_CALLBACK(+[](GtkGestureDrag* g, double x, double y, gpointer p) {
            auto* q = static_cast<View*>(p);
            if (q->w->penDown(*q, GTK_EVENT_CONTROLLER(g), x, y, gtk_gesture_single_get_current_button(GTK_GESTURE_SINGLE(g)))) return;
            q->w->dragBegin(*q, x, y, gtk_gesture_single_get_current_button(GTK_GESTURE_SINGLE(g)), gtk_event_controller_get_current_event_state(GTK_EVENT_CONTROLLER(g)));
        }), &v);
        g_signal_connect(d, "drag-update", G_CALLBACK(+[](GtkGestureDrag* g, double x, double y, gpointer p) {
            auto* q = static_cast<View*>(p);
            if (q->w->pen_) { q->w->penMove(*q, GTK_EVENT_CONTROLLER(g), q->startX + x, q->startY + y); return; }
            q->w->dragUpdate(*q, q->startX + x, q->startY + y);
        }), &v);
        g_signal_connect(d, "drag-end", G_CALLBACK(+[](GtkGestureDrag* g, double, double, gpointer p) {
            auto* q = static_cast<View*>(p);
            if (q->w->pen_) { q->w->penUp(); return; }
            q->w->dragEnd(*q, gtk_event_controller_get_current_event_state(GTK_EVENT_CONTROLLER(g)));
        }), &v);
        gtk_widget_add_controller(v.area, GTK_EVENT_CONTROLLER(d));
        GtkEventController* m = gtk_event_controller_motion_new();
        g_signal_connect(m, "motion", G_CALLBACK(+[](GtkEventControllerMotion*, double x, double y, gpointer p) {
            auto* q = static_cast<View*>(p);
            q->mouseX = x; q->mouseY = y;
            if (q->w->drawing_ || q->w->sketching_) gtk_widget_queue_draw(q->area);
        }), &v);
        g_signal_connect(m, "leave", G_CALLBACK(+[](GtkEventControllerMotion*, gpointer p) {
            auto* q = static_cast<View*>(p);
            q->mouseX = q->mouseY = -1000;
            if (q->w->sketching_) gtk_widget_queue_draw(q->area);
        }), &v);
        gtk_widget_add_controller(v.area, m);
        GtkEventController* s = gtk_event_controller_scroll_new(GTK_EVENT_CONTROLLER_SCROLL_VERTICAL);
        g_signal_connect(s, "scroll", G_CALLBACK(+[](GtkEventControllerScroll*, double, double dy, gpointer p) -> gboolean {
            auto* q = static_cast<View*>(p);
            q->w->scroll(*q, dy);
            return TRUE;
        }), &v);
        gtk_widget_add_controller(v.area, s);
        if (i) {
            GtkGesture* twice = gtk_gesture_click_new();
            g_signal_connect(twice, "pressed", G_CALLBACK(+[](GtkGestureClick*, int n, double x, double y, gpointer p) {
                auto* q = static_cast<View*>(p);
                if (n != 2 || !q->w->plan_) return;
                const PlanFrame f = q->w->planFrame(q->kind);
                const art::Id hit = q->w->plan_->pick(f.side, f.toPlan(x, y), 5 / f.scale(), 0);
                q->w->fitPlan(hit ? art::groupOf(q->w->scene(), hit) : 0);
            }), &v);
            gtk_widget_add_controller(v.area, GTK_EVENT_CONTROLLER(twice));
        }
    }
    GtkGesture* c = gtk_gesture_click_new();
    g_signal_connect(c, "pressed", G_CALLBACK(+[](GtkGestureClick*, int n, double x, double y, gpointer p) {
        if (n == 2) static_cast<Window*>(p)->doubleClick(x, y);
    }), this);
    gtk_widget_add_controller(view_[Main].area, GTK_EVENT_CONTROLLER(c));
}
void Window::fitPage() {
    const int w = gtk_widget_get_width(view_[Main].area), h = gtk_widget_get_height(view_[Main].area);
    if (!fit_ || w < 50 || h < 50) return;
    const Rect r = comic_.fullPage();
    scale_ = std::min((w - 40) / r.w, (h - 40) / r.h);
    ox_ = (w - comic_.format.width * scale_) / 2;
    oy_ = (h - comic_.format.height * scale_) / 2;
}
Rect Window::frame(int w, int h) {
    const Rect b = panel()->box();
    const double k = std::min((w - 24) / b.w, (h - 24) / b.h);
    return {std::floor((w - b.w * k) / 2), std::floor((h - b.h * k) / 2), std::floor(b.w * k), std::floor(b.h * k)};
}
bool Window::isPiece(art::Id id) {
    const art::Node* n = look().find(id);
    if (!n) return false;
    const art::Id unit = scene().unitOf(id);
    return unit != id && scene().find(unit)->jointed;
}
art::Camera Window::sideCamera(Kind k) {
    art::Camera c;
    const Vec3 dir = k == Top ? Vec3{0, 0, 60} : k == Front ? Vec3{0, -60, 0} : Vec3{60, 0, 0};
    c.pose = art::Camera::lookAt(planCenter_ + dir, planCenter_);
    c.ortho = true;
    c.orthoHeight = sideHeight_;
    return c;
}
PlanFrame Window::planFrame(Kind k) {
    PlanFrame f;
    f.side = k == Top ? art::PlanSide::Top : k == Front ? art::PlanSide::Front : art::PlanSide::Side;
    f.w = gtk_widget_get_width(view_[k].area); f.h = std::max(1, gtk_widget_get_height(view_[k].area));
    f.center = art::onPlan(f.side, planCenter_);
    f.metres = sideHeight_;
    return f;
}
void Window::movePlanCenter(Kind k, const art::Point2& c) {
    if (k == Top) { planCenter_.x = c.x; planCenter_.y = c.y; }
    else { (k == Front ? planCenter_.x : planCenter_.y) = c.x; planCenter_.z = c.y; }
    queuePlans();
}
void Window::queuePlans() { for (View& v : view_) if (v.kind != Main) gtk_widget_queue_draw(v.area); }
void Window::fitPlan(art::Id group) {
    if (!plan_) return;
    double need = 0.8;
    art::Point2 mid[3];
    for (const Kind k : {Top, Front, Side}) {
        const PlanFrame f = planFrame(k);
        art::Point2 lo, hi;
        const art::PlanGroup* g = group ? plan_->find(group) : nullptr;
        if (g) { lo = g->lo[size_t(f.side)]; hi = g->hi[size_t(f.side)]; }
        else if (!plan_->bounds(f.side, lo, hi)) {
            if (k != Top) continue;                     // solo hay suelo: que se vea dónde cambia
            lo = hi = {planCenter_.x, planCenter_.y};
            plan_->reachBorders(lo, hi, 60);
        } else if (k == Top) plan_->reachBorders(lo, hi, 60);
        need = std::max({need, (hi.y - lo.y) * 1.25, (hi.x - lo.x) * 1.15 * f.h / std::max(1.0, f.w)});
        mid[size_t(f.side)] = {(lo.x + hi.x) / 2, (lo.y + hi.y) / 2};
    }
    planCenter_ = {mid[0].x, mid[0].y, mid[1].y};
    sideHeight_ = std::clamp(need, 0.3, 2000.0);
    queuePlans();
}
void Window::refreshPlan() {
    if (!inScene_ || !panel() || !planner_) return;
    // Copiar una escena es inmediato: comparte sus elementos hasta que cambien.
    planner_->submit([snap = scene()](const auto&) { return std::make_shared<const art::Plan>(art::planOf(snap)); },
        [this, epoch = epoch_](std::shared_ptr<const art::Plan> p) { if (epoch == epoch_) { plan_ = std::move(p); queuePlans(); } }, true);
}
void Window::refresh(bool quick) {
    if (!worker_) return;
    if (shelf_) fitBench();
    if (fineTimer_) { g_source_remove(fineTimer_); fineTimer_ = 0; }
    fitPage();
    const auto res = res_;
    // Al terminar el movimiento se repite con calidad completa.
    const auto put = [this, quick, epoch = epoch_](art::Image im) {
        if (epoch != epoch_) return;
        View& v = view_[Main];
        if (v.image) cairo_surface_destroy(v.image);
        v.image = toSurface(im);
        gtk_widget_queue_draw(v.area);
        if (std::exchange(planWait_, false)) refreshPlan();
        if (!quick) return;
        if (fineTimer_) g_source_remove(fineTimer_);
        fineTimer_ = g_timeout_add(180, [](gpointer p) -> gboolean {
            auto* w = static_cast<Window*>(p);
            w->fineTimer_ = 0;
            w->refresh(false);
            return G_SOURCE_REMOVE;
        }, this);
    };
    const auto filled = [](art::Image im) { return im.rgb.empty() ? std::optional<art::Image>() : std::optional<art::Image>(std::move(im)); };
    gtk_widget_queue_draw(view_[Main].area);
    if (!inScene_ || !panel()) {
        const auto snap = std::make_shared<const comic::Comic>(comic_);
        const double dpi = std::clamp(scale_ * 25.4, 12.0, 300.0) * (quick ? 0.6 : 1);
        const size_t pg = page_;
        const auto cache = cache_;
        const size_t fresh = ++shots_;
        for (auto& [s2, n] : pending_) if (!n) n = fresh;     // esta imagen ya los lleva
        const auto done = [this, put, fresh](art::Image im) {
            pending_.erase(std::remove_if(pending_.begin(), pending_.end(), [&](const auto& q) { return q.second && q.second <= fresh; }), pending_.end());
            put(std::move(im));
        };
        worker_->submit([=](const auto& stale) {
            comic::ComposeOptions o;
            o.dpi = std::max(dpi, 10.0); o.samples = quick ? 1 : 2; o.cancelled = stale; o.cache = cache; o.draft = quick;
            return filled(comic::composePage(*snap, pg, res, o));
        }, done, quick);
        return;
    }
    const Panel& p = *panel();
    const int w = gtk_widget_get_width(view_[Main].area), h = gtk_widget_get_height(view_[Main].area);
    if (!planWait_) refreshPlan();
    if (w < 40 || h < 40) return;
    const Rect f = frame(w, h);
    const double shrink = quick ? coarse_ : 1;
    art::RenderSettings rs;
    rs.width = std::max(1, int(f.w / shrink)); rs.height = std::max(1, int(f.h / shrink));
    rs.dpi = std::clamp(f.w / p.box().w * 25.4 / shrink, 10.0, 2400.0);  // el grosor de línea será el impreso
    rs.samples = quick ? 1 : 3;
    rs.draft = quick;
    auto st = res_.styles.find(p.style.empty() ? comic_.style : p.style);
    if (st == res_.styles.end()) st = res_.styles.begin();
    const auto took = std::make_shared<double>(0);
    worker_->submit([snap = scene(), cam = p.camera, style = st->second, rs, took, filled](const auto& stale) mutable {
        rs.cancelled = stale;
        const gint64 t = g_get_monotonic_time();
        art::Image im = art::render(snap, cam, style, rs);
        *took = double(g_get_monotonic_time() - t) / 1000;
        return filled(std::move(im));
    }, [this, put, quick, took](art::Image im) {
        // En un movimiento, la nitidez se adapta a lo que da el ordenador.
        if (quick) coarse_ = std::clamp(*took > 110 ? coarse_ * 1.25 : *took < 45 ? coarse_ / 1.25 : coarse_, 1.25, 3.0);
        put(std::move(im));
    }, quick);
}
void Window::draw(View& v, cairo_t* cr, int w, int h) {
    cairo_set_source_rgb(cr, 0.36, 0.37, 0.40);
    cairo_paint(cr);
    const auto blit = [&](const Rect& r) {
        if (!v.image) return;
        cairo_save(cr);
        cairo_translate(cr, r.x, r.y);
        cairo_scale(cr, r.w / cairo_image_surface_get_width(v.image), r.h / cairo_image_surface_get_height(v.image));
        cairo_set_source_surface(cr, v.image, 0, 0);
        cairo_paint(cr);
        cairo_restore(cr);
    };
    const auto dot = [&](double x, double y, double r, double g, double b, bool square = false) {
        if (square) cairo_rectangle(cr, x - 5, y - 5, 10, 10); else cairo_arc(cr, x, y, 5, 0, 2 * G_PI);
        cairo_set_source_rgb(cr, r, g, b); cairo_fill_preserve(cr);
        cairo_set_source_rgb(cr, 1, 1, 1); cairo_set_line_width(cr, 1.5); cairo_stroke(cr);
    };
    const auto waiting = [&](const char* text, double x, double y) {
        cairo_set_source_rgb(cr, 0.82, 0.84, 0.88);
        cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
        cairo_set_font_size(cr, 13);
        cairo_move_to(cr, x, y);
        cairo_show_text(cr, text);
        cairo_new_path(cr);
    };
    const Panel* p = panel();
    if (v.kind == Main && !v.image) waiting(tr("Dibujando…"), 16, 26);
    if (inScene_ && p) {
        const Rect f = v.kind == Main ? frame(w, h) : Rect{0, 0, double(w), double(h)};
        if (v.kind == Main) blit(f);
        else if (!plan_) {
            waiting(tr("Preparando el plano…"), 12, 22);
            return;
        } else {
            std::vector<art::Id> parts;
            if (const art::Node* n = look().find(node_)) {      // de una puerta, todas sus piezas; de un brazo, solo el brazo
                parts.push_back(node_);
                if (!isPiece(n->id)) for (const art::Node& q : std::as_const(scene()).nodes()) if (std::binary_search(parts.begin(), parts.end(), q.parent)) parts.insert(std::upper_bound(parts.begin(), parts.end(), q.id), q.id);
            }
            drawPlan(cr, *plan_, planFrame(v.kind), node_ ? art::groupOf(scene(), node_) : 0, node_, parts);
        }
        const art::Camera cam = v.kind == Main ? p->camera : sideCamera(v.kind);
        cairo_rectangle(cr, f.x, f.y, f.w, f.h);
        cairo_clip(cr);
        const auto at = [&](const Vec3& q) { Vec3 s = art::projectPoint(cam, int(f.w), int(f.h), q); s.x += f.x; s.y += f.y; return s; };
        if (look().find(node_) && !(shelf_ && node_ == scene().unitOf(node_))) {  // ejes del sistema de referencia del elemento
            const art::Mat4 m = scene().worldMatrix(node_);
            const Vec3 o = at(m.translation());
            const Vec3 axes[] = {{0.6, 0, 0}, {0, 0.6, 0}, {0, 0, 0.6}};
            const double rgb[3][3] = {{0.9, 0.15, 0.15}, {0.1, 0.65, 0.2}, {0.15, 0.35, 0.95}};
            for (int i = 0; i < 3 && o.z > 0; ++i) {
                const Vec3 e = at(m.point(axes[i]));
                if (e.z <= 0) continue;
                cairo_set_source_rgb(cr, rgb[i][0], rgb[i][1], rgb[i][2]);
                cairo_set_line_width(cr, 2.5);
                cairo_move_to(cr, o.x, o.y); cairo_line_to(cr, e.x, e.y); cairo_stroke(cr);
            }
        }
        if (v.kind != Main) {
            const Vec3 c = at(p->camera.pose.pos), t = at(p->target);
            cairo_set_source_rgba(cr, 0.95, 0.5, 0.05, 0.9);
            cairo_set_line_width(cr, 1.5);
            cairo_move_to(cr, c.x, c.y); cairo_line_to(cr, t.x, t.y); cairo_stroke(cr);
            dot(t.x, t.y, 0.95, 0.5, 0.05);
            // Una cámara fuera de la vista se muestra en el borde.
            dot(std::clamp(c.x, 7.0, w - 7.0), std::clamp(c.y, 7.0, h - 7.0), 0.95, 0.5, 0.05, true);
        }
        return;
    }
    if (v.kind != Main) return;
    const Rect full = comic_.fullPage();
    blit({ox_ + full.x * scale_, oy_ + full.y * scale_, full.w * scale_, full.h * scale_});
    const double one = 1.0;
    cairo_set_line_width(cr, one);
    cairo_set_source_rgba(cr, 0.85, 0.1, 0.1, 0.7);
    cairo_rectangle(cr, ox_, oy_, comic_.format.width * scale_, comic_.format.height * scale_);
    cairo_stroke(cr);
    const double dash[] = {4, 4}, m = comic_.format.margin;
    cairo_set_dash(cr, dash, 2, 0);
    cairo_set_source_rgba(cr, 0.1, 0.4, 0.9, 0.5);
    cairo_rectangle(cr, ox_ + m * scale_, oy_ + m * scale_, (comic_.format.width - 2 * m) * scale_, (comic_.format.height - 2 * m) * scale_);
    cairo_stroke(cr);
    cairo_set_dash(cr, nullptr, 0, 0);
    const auto trace = [&](const Panel& q) {
        for (const comic::Vec2& a : comic::outline(q)) cairo_line_to(cr, ox_ + a.x * scale_, oy_ + a.y * scale_);
        cairo_close_path(cr);
    };
    for (const Panel& q : page().panels) {  // indicación solo en pantalla: no se imprime
        if (!q.blank() || !q.sketch.empty() || (sketching_ && &q == p)) continue;
        const Rect b = q.box();
        cairo_save(cr);
        trace(q);
        cairo_clip(cr);
        cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
        cairo_set_source_rgba(cr, 0.35, 0.4, 0.5, 0.9);
        const char* text[] = {tr("En blanco"), tr("Doble clic: elegir escena")};
        for (int i = 0; i < 2; ++i) {
            cairo_text_extents_t e;
            cairo_set_font_size(cr, i ? 12 : 15);
            cairo_text_extents(cr, text[i], &e);
            cairo_move_to(cr, ox_ + (b.x + b.w / 2) * scale_ - e.width / 2, oy_ + (b.y + b.h / 2) * scale_ + (i ? 16 : -4));
            cairo_show_text(cr, text[i]);
        }
        cairo_new_path(cr);
        cairo_restore(cr);
    }
    if (other_ >= 0 && other_ < int(page().panels.size())) {
        trace(page().panels[size_t(other_)]);
        cairo_set_source_rgb(cr, 0.2, 0.75, 0.4); cairo_set_line_width(cr, 3); cairo_stroke(cr);
    }
    for (const Panel& q : page().panels) {  // aviso solo en pantalla
        if (!review_.count(size_t(&q - page().panels.data()))) continue;
        const Rect b = q.box();
        const double x = ox_ + (b.x + b.w) * scale_ - 15, y = oy_ + b.y * scale_ + 15;
        cairo_arc(cr, x, y, 10, 0, 2 * G_PI);
        cairo_set_source_rgb(cr, 0.95, 0.55, 0.05); cairo_fill_preserve(cr);
        cairo_set_source_rgb(cr, 1, 1, 1); cairo_set_line_width(cr, 1.5); cairo_stroke(cr);
        cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
        cairo_set_font_size(cr, 15);
        cairo_move_to(cr, x - 2.7, y + 5.5); cairo_show_text(cr, "!"); cairo_new_path(cr);
    }
    if (sketching_ && p) { drawSketch(v, cr); return; }
    if (p) {
        trace(*p);
        cairo_set_source_rgb(cr, 0.13, 0.5, 0.95); cairo_set_line_width(cr, 3); cairo_stroke(cr);
        const Rect b = p->box();
        for (int i = 0; i < 4; ++i) dot(ox_ + (b.x + (i & 1) * b.w) * scale_, oy_ + (b.y + (i >> 1) * b.h) * scale_, 0.13, 0.5, 0.95, true);
    }
    if (const comic::Text* t = text()) {
        const Rect b = t->box;
        cairo_save(cr);
        cairo_translate(cr, ox_ + (b.x + b.w / 2) * scale_, oy_ + (b.y + b.h / 2) * scale_);
        cairo_rotate(cr, -t->angle * G_PI / 180);
        const double bw = b.w * scale_ / 2, bh = b.h * scale_ / 2;
        cairo_rectangle(cr, -bw, -bh, 2 * bw, 2 * bh);
        cairo_set_source_rgb(cr, 0.75, 0.25, 0.85); cairo_set_line_width(cr, 1.5); cairo_stroke(cr);
        for (int i = 0; i < 4; ++i) dot(i & 1 ? bw : -bw, i >> 1 ? bh : -bh, 0.75, 0.25, 0.85, true);
        cairo_restore(cr);
        if (t->hasTail && t->balloon != comic::Balloon::Caption && t->balloon != comic::Balloon::None) dot(ox_ + t->tail.x * scale_, oy_ + t->tail.y * scale_, 0.95, 0.5, 0.05);
    }
    if (const comic::Picture* q = picture()) {
        const Rect b = q->box;
        cairo_save(cr);
        cairo_translate(cr, ox_ + (b.x + b.w / 2) * scale_, oy_ + (b.y + b.h / 2) * scale_);
        cairo_rotate(cr, -q->angle * G_PI / 180);
        const double bw = b.w * scale_ / 2, bh = b.h * scale_ / 2;
        cairo_rectangle(cr, -bw, -bh, 2 * bw, 2 * bh);
        cairo_set_source_rgb(cr, 0.05, 0.6, 0.5); cairo_set_line_width(cr, 2); cairo_stroke(cr);
        for (int i = 0; i < 4; ++i) dot(i & 1 ? bw : -bw, i >> 1 ? bh : -bh, 0.05, 0.6, 0.5, true);
        cairo_restore(cr);
    }
    if (drawing_) {
        for (const comic::Vec2& a : polygon_) cairo_line_to(cr, ox_ + a.x * scale_, oy_ + a.y * scale_);
        cairo_line_to(cr, v.mouseX, v.mouseY);
        cairo_set_source_rgb(cr, 0.9, 0.2, 0.5); cairo_set_line_width(cr, 2); cairo_stroke(cr);
        for (const comic::Vec2& a : polygon_) dot(ox_ + a.x * scale_, oy_ + a.y * scale_, 0.9, 0.2, 0.5);
    }
}

// ---------------------------------------------------------------- ratón y teclado
void Window::dragBegin(View& v, double x, double y, unsigned button, GdkModifierType mods) {
    v.startX = v.lastX = x; v.startY = v.lastY = y;
    if (shelf_ && !inScene_) { v.drag = Drag::None; return; }        // la biblioteca aún está cargando el elemento
    v.moved = v.aiming = v.rotate = false;
    v.drag = Drag::None;
    gtk_widget_grab_focus(v.area);
    const int w = gtk_widget_get_width(v.area), h = gtk_widget_get_height(v.area);
    if (inScene_ && panel()) {
        v.drill = false;
        if (sitting_ && button == 1) {
            const Rect f = v.kind == Main ? frame(w, h) : Rect{0, 0, double(w), double(h)};
            sitAt(v.kind == Main ? panel()->camera : sideCamera(v.kind), int(f.w), int(f.h), x - f.x, y - f.y);
            return;
        }
        if (joining_ && button == 1) {
            const Rect f = v.kind == Main ? frame(w, h) : Rect{0, 0, double(w), double(h)};
            joinAt(v.kind == Main ? panel()->camera : sideCamera(v.kind), int(f.w), int(f.h), x - f.x, y - f.y, mods & GDK_SHIFT_MASK);
            return;
        }
        if (v.kind == Main) {
            v.drag = button == 1 ? Drag::Orbit : Drag::Pan;
            const Rect f = frame(w, h);
            v.pressed = button == 1 ? art::pick(scene(), panel()->camera, int(f.w), int(f.h), x - f.x, y - f.y).node : 0;
            // Con el personaje ya elegido, cualquier pieza suya se arrastra directamente.
            if (v.pressed && node_ && art::groupOf(scene(), node_) == art::groupOf(scene(), v.pressed) && (carrier(v.pressed) || heldBy(v.pressed) == scene().unitOf(node_))) v.drag = Drag::TurnNode;
            v.rotate = mods & GDK_ALT_MASK;
            return;
        }
        if (button != 1) { v.drag = Drag::PanPlan; return; }
        const art::Camera cam = sideCamera(v.kind);
        const Vec3 c = art::projectPoint(cam, w, h, panel()->camera.pose.pos), t = art::projectPoint(cam, w, h, panel()->target);
        const auto close = [&](double a, double b) { return std::fabs(a - x) < 10 && std::fabs(b - y) < 10; };
        if (close(std::clamp(c.x, 7.0, w - 7.0), std::clamp(c.y, 7.0, h - 7.0))) { v.drag = Drag::MoveCamera; return; }
        if (close(t.x, t.y)) { v.drag = Drag::MoveTarget; return; }
        const PlanFrame f = planFrame(v.kind);
        art::Id hit = plan_ ? plan_->pick(f.side, f.toPlan(x, y), 5 / f.scale(), node_ ? art::groupOf(scene(), node_) : 0) : 0;
        if (isLand(hit)) hit = 0;                            // el terreno no se arrastra
        v.pressed = hit;
        if (!hit || !scene().find(hit)) { v.pressed = 0; v.drag = Drag::PanPlan; return; }
        // Primer clic: el conjunto. Otro clic (o Ctrl+clic): la pieza.
        const art::Id root = art::groupOf(scene(), hit);
        if (mods & GDK_CONTROL_MASK) node_ = selectable(hit);
        else if (!node_ || art::groupOf(scene(), node_) != root) node_ = root;
        else v.drill = true;
        v.drag = isPiece(node_) && !(mods & GDK_SHIFT_MASK) ? grabPiece(mods & GDK_ALT_MASK) : Drag::MoveNode;
        message(isPiece(node_) ? tr(kHintPiece) : heldBy(node_) ? tr(kHintHeld) : scene().find(root)->jointed ? tr(kHintNode) : tr(kHintObject));
        rebuildProperties();
        queuePlans();
        gtk_widget_queue_draw(view_[Main].area);
        return;
    }
    if (v.kind != Main) return;
    if (button != 1) { v.drag = Drag::Scroll; return; }
    const comic::Vec2 q = toPage(x, y);
    if (drawing_) { polygon_.push_back(q); gtk_widget_queue_draw(v.area); return; }
    if (const comic::Text* t = text()) {
        const auto close = [&](comic::Vec2 a) { return std::fabs(ox_ + a.x * scale_ - x) < 9 && std::fabs(oy_ + a.y * scale_ - y) < 9; };
        if (t->hasTail && t->balloon != comic::Balloon::Caption && t->balloon != comic::Balloon::None && close(t->tail)) { v.drag = Drag::MoveTail; return; }
        for (int i = 0; i < 4; ++i) {
            const auto [s, c] = art::det::sincos(art::rad(t->angle));
            const double hx = (i & 1 ? 0.5 : -0.5) * t->box.w, hy = (i >> 1 ? 0.5 : -0.5) * t->box.h;
            if (close({t->box.x + t->box.w / 2 + hx * c + hy * s, t->box.y + t->box.h / 2 - hx * s + hy * c})) { v.corner = i; v.drag = Drag::ResizeText; return; }
        }
    }
    for (int i = int(page().texts.size()) - 1; i >= 0; --i)
        if (page().texts[size_t(i)].contains(q)) { selectText(i); v.drag = Drag::MoveText; return; }
    if (const comic::Picture* t = picture())
        for (int i = 0; i < 4; ++i) {
            const comic::Vec2 m{t->box.x + t->box.w / 2, t->box.y + t->box.h / 2};
            const comic::Vec2 a = comic::rotated({m.x + (i & 1 ? 0.5 : -0.5) * t->box.w, m.y + (i >> 1 ? 0.5 : -0.5) * t->box.h}, m, t->angle);
            if (std::fabs(ox_ + a.x * scale_ - x) < 9 && std::fabs(oy_ + a.y * scale_ - y) < 9) { v.corner = i; v.drag = Drag::ResizePicture; return; }
        }
    const auto grab = [&](bool behind) {
        for (int i = int(page().pictures.size()) - 1; i >= 0; --i) {
            const comic::Picture& t = page().pictures[size_t(i)];
            if (t.behind == behind && t.contains(q)) { selectPicture(i); v.drag = Drag::MovePicture; return true; }
        }
        return false;
    };
    if (grab(false)) return;
    if (const Panel* p = panel()) {
        const Rect b = p->box();
        for (int i = 0; i < 4; ++i)
            if (std::fabs(ox_ + (b.x + (i & 1) * b.w) * scale_ - x) < 9 && std::fabs(oy_ + (b.y + (i >> 1) * b.h) * scale_ - y) < 9) {
                v.corner = i;
                v.drag = Drag::ResizePanel;
                return;
            }
    }
    int hit = -1;
    for (int i = int(page().panels.size()) - 1; i >= 0 && hit < 0; --i)
        if (page().panels[size_t(i)].contains(q)) hit = i;
    if ((mods & GDK_SHIFT_MASK) && panel() && hit >= 0 && hit != panel_) {
        other_ = hit;
        gtk_widget_queue_draw(v.area);
        return;
    }
    if (hit < 0 && grab(true)) return;
    select(hit);
    if (hit < 0) return;
    // Un panel a página completa (portada) no se arrastra: sería casi siempre un descuido.
    const Rect whole = panel()->box();
    if (whole.x <= 0.1 && whole.y <= 0.1 && whole.x + whole.w >= comic_.format.width - 0.1 && whole.y + whole.h >= comic_.format.height - 0.1) return;
    v.drag = Drag::MovePanel;
    // Cada texto o imagen va con el panel visible bajo su centro.
    const auto over = [&](const Rect& b) {
        const comic::Vec2 m{b.x + b.w / 2, b.y + b.h / 2};
        for (int k = int(page().panels.size()) - 1; k >= 0; --k) if (page().panels[size_t(k)].contains(m)) return k == hit;
        return false;
    };
    carried_.clear();
    carriedPictures_.clear();
    for (size_t i = 0; i < page().texts.size(); ++i) if (over(page().texts[i].box)) carried_.push_back(i);
    for (size_t i = 0; i < page().pictures.size(); ++i) if (!page().pictures[i].behind && over(page().pictures[i].box)) carriedPictures_.push_back(i);
}
void Window::dragUpdate(View& v, double x, double y) {
    if (v.drag == Drag::None) return;
    if (!v.moved) {
        if (std::fabs(x - v.startX) + std::fabs(y - v.startY) < 4) return;
        v.moved = true;
        if (v.kind == Main && v.drag == Drag::TurnNode) {
            const art::Id held = heldBy(v.pressed);
            if (held && held == scene().unitOf(node_) && !isPiece(v.pressed)) {   // el objeto unido ya elegido
                node_ = held;
                v.drag = v.rotate ? Drag::TurnNode : Drag::SlideNode;
                message(tr(kHintHeld));
            } else {
                node_ = carrier(v.pressed);
                v.drag = grabPiece(v.rotate);
                message(tr(kHintPiece));
            }
        }
        if (v.drag != Drag::Scroll && v.drag != Drag::PanPlan) { history_.push(comic_); touch(); lastEdit_.clear(); updateTitle(); }
    }
    const double dx = x - v.lastX, dy = y - v.lastY;
    v.lastX = x; v.lastY = y;
    if (v.drag == Drag::PanPlan) {
        const PlanFrame f = planFrame(v.kind);
        movePlanCenter(v.kind, {f.center.x - dx / f.scale(), f.center.y + dy / f.scale()});
        return;
    }
    if (v.drag == Drag::Scroll) { fit_ = sketchFit_ = false; ox_ += dx; oy_ += dy; gtk_widget_queue_draw(v.area); return; }
    if (comic::Text* t = text()) {
        const double ex = dx / scale_, ey = dy / scale_;
        if (v.drag == Drag::MoveText) { t->box.x += ex; t->box.y += ey; t->tail.x += ex; t->tail.y += ey; }
        if (v.drag == Drag::MoveTail) { t->tail.x += ex; t->tail.y += ey; }
        if (v.drag == Drag::ResizeText) {  // desplazamiento en los ejes del texto; el centro no se mueve
            const auto [s, c] = art::det::sincos(art::rad(t->angle));
            const double gx = (ex * c - ey * s) * (v.corner & 1 ? 2 : -2), gy = (ex * s + ey * c) * (v.corner >> 1 ? 2 : -2);
            const comic::Vec2 m{t->box.x + t->box.w / 2, t->box.y + t->box.h / 2};
            t->box.w = std::max(5.0, t->box.w + gx);
            if (!t->autoHeight) t->box.h = std::max(3.0, t->box.h + gy);
            t->fit(*res_.fonts);
            t->box.x = m.x - t->box.w / 2; t->box.y = m.y - t->box.h / 2;
        }
        refresh(true);
        return;
    }
    if (comic::Picture* t = picture()) {
        const double ex = dx / scale_, ey = dy / scale_;
        if (v.drag == Drag::MovePicture) { t->box.x += ex; t->box.y += ey; }
        if (v.drag == Drag::ResizePicture) {  // la esquina opuesta queda fija
            const comic::Vec2 m{t->box.x + t->box.w / 2, t->box.y + t->box.h / 2}, d = comic::rotated({ex, ey}, {0, 0}, -t->angle);
            const double sx = v.corner & 1 ? 1 : -1, sy = v.corner >> 1 ? 1 : -1, ratio = t->box.h / t->box.w;
            double w = std::max(2.0, t->box.w + sx * d.x), nh = std::max(2.0, t->box.h + sy * d.y);
            if (t->keepRatio) {
                w = std::max(2.0, t->box.w + (sx * d.x + sy * d.y * ratio) / (1 + ratio * ratio));
                nh = w * ratio;
            }
            const comic::Vec2 c = comic::rotated({m.x + sx * (w - t->box.w) / 2, m.y + sy * (nh - t->box.h) / 2}, m, t->angle);
            t->box = {c.x - w / 2, c.y - nh / 2, w, nh};
        }
        refresh(true);
        return;
    }
    Panel* p = panel();
    if (!p) return;
    const int h = gtk_widget_get_height(v.area);
    if (v.drag == Drag::MovePanel) {
        const double ex = dx / scale_, ey = dy / scale_;
        for (comic::Vec2& q : p->points) { q.x += ex; q.y += ey; }
        for (const size_t i : carriedPictures_) { page().pictures[i].box.x += ex; page().pictures[i].box.y += ey; }
        for (const size_t i : carried_) {
            comic::Text& t = page().texts[i];
            t.box.x += ex; t.box.y += ey; t.tail.x += ex; t.tail.y += ey;
        }
    } else if (v.drag == Drag::ResizePanel) {
        Rect b = p->box();
        const double ex = dx / scale_, ey = dy / scale_;
        if (v.corner & 1) b.w += ex; else { b.x += ex; b.w -= ex; }
        if (v.corner >> 1) b.h += ey; else { b.y += ey; b.h -= ey; }
        if (b.w >= 5 && b.h >= 5) p->setBox(b);
    } else if (v.drag == Drag::Orbit) {
        const double z = p->camera.pose.pos.z;
        const art::Camera before = p->camera;
        p->camera.orbit(p->target, -dx * 0.006, -dy * 0.006);
        if (z > 0 && p->camera.pose.pos.z < 0.05) {  // el suelo está en z = 0
            p->camera = before;
            p->camera.orbit(p->target, -dx * 0.006, 0);
        }
    } else if (v.drag == Drag::TurnNode || v.drag == Drag::ReachNode || v.drag == Drag::HipsNode || v.drag == Drag::SlideNode) {
        const int w = gtk_widget_get_width(v.area);
        if (v.kind == Main) {
            const Rect f = frame(w, h);
            dragPiece(v, p->camera, int(f.w), int(f.h), x - dx - f.x, y - dy - f.y, x - f.x, y - f.y);
        } else dragPiece(v, sideCamera(v.kind), w, h, x - dx, y - dy, x, y);
    } else if (v.drag == Drag::Pan) {
        const double k = art::length(p->camera.pose.pos - p->target) / h;
        const Vec3 before = p->camera.pose.pos;
        p->camera.pan(-dx * k, dy * k);
        p->target = p->target + (p->camera.pose.pos - before);
    } else {
        const double k = sideHeight_ / h;
        const Vec3 d = sideCamera(v.kind).pose.rot.rotate({dx * k, -dy * k, 0});
        if (v.drag == Drag::MoveNode && scene().find(node_)) {
            art::Node* n = scene().find(whole(node_));
            n->local.pos = n->local.pos + (n->parent ? scene().worldMatrix(n->parent).rigidInverse().rotate(d) : d);
        } else {
            const Vec3 eye = v.drag == Drag::MoveCamera ? p->camera.pose.pos + d : p->camera.pose.pos;
            const Vec3 to = v.drag == Drag::MoveTarget ? p->target + d : p->target;
            if (art::length(eye - to) > 0.05) { p->camera.pose = art::Camera::lookAt(eye, to); p->target = to; }
        }
    }
    updatePlace();
    refresh(true);
}
// Conjunto suelto que lleva otro: la espada en la mano, las chispas en la espada.
art::Id Window::heldBy(art::Id id) {
    const art::Id unit = scene().unitOf(id);
    const art::Node* n = look().find(unit);
    return n && n->parent ? unit : 0;
}
// Pieza articulada que hay que mover al arrastrar algo: si es un objeto unido, la mano que lo lleva.
art::Id Window::carrier(art::Id id) {
    while (id && !isPiece(id)) {
        const art::Node* n = look().find(scene().unitOf(id));
        id = n ? n->parent : 0;
    }
    return id;
}
void Window::joinAt(const art::Camera& cam, int w, int h, double x, double y, bool stay) {
    const art::Id unit = std::exchange(joining_, 0);
    if (!scene().find(unit)) return;
    art::Scene rest = scene();                  // lo que se une no tapa lo que hay detrás
    rest.find(unit)->visible = false;
    const art::Hit hit = art::pick(rest, cam, w, h, x, y);
    if (!hit.node) { message(tr("Ahí no hay ninguna pieza (los suelos bloqueados no cuentan). Pulsa otra vez «Unir con un clic»")); return; }
    edit("", [&] { scene().attach(unit, hit.node, stay ? nullptr : &hit.point); });
    node_ = unit;
    rebuildProperties();
    refresh(false);
    message(tr("Unido a ") + ownerName(unit) + tr(". Ahora se mueve con esa pieza"));
}
void Window::sitAt(const art::Camera& cam, int w, int h, double x, double y) {
    const art::Id who = std::exchange(sitting_, 0);
    const art::Rig* r = rig(who);
    rebuildProperties();
    if (!look().find(who) || !r) return;
    art::Scene rest = scene();                  // quien se sienta no tapa el asiento
    rest.find(who)->visible = false;
    const art::Hit hit = art::pick(rest, cam, w, h, x, y);
    art::Seat seat;
    if (!hit.node || !art::findSeat(rest, art::groupOf(rest, hit.node), hit.point, seat)) { message(tr("Ahí no hay dónde sentarse: hace falta una silla, un sofá, una cama… Pulsa otra vez «Sentar con un clic»")); return; }
    const art::Json pose = lib_.load("poses/sentado");
    edit("", [&] { art::sit(scene(), who, *r, pose, seat); });
    node_ = who;
    refresh(true);
    message(tr("Sentado. Puedes arrastrar sus manos y pies, o cambiar la pose de los brazos"));
}
std::string Window::ownerName(art::Id unit) {
    const art::Node* n = look().find(unit);
    const art::Node* p = n ? look().find(n->parent) : nullptr;
    if (!p) return "";
    const art::Id u = scene().unitOf(p->id);
    return u == p->id ? trName(p->name) : trName(scene().find(u)->name) + " › " + trName(p->name);
}
art::Id Window::whole(art::Id id) {
    const art::Node* n = look().find(id);
    return n && n->made ? scene().unitOf(id) : id;
}
// De un edificio se eligen el conjunto, las puertas y las ventanas.
art::Id Window::selectable(art::Id id) {
    const art::Id o = art::openingOf(scene(), id);
    return o ? o : whole(id);
}
void Window::changeBuilding(const std::function<void(art::Building&)>& f) {
    const art::Id unit = scene().unitOf(node_);
    const art::Node* n = look().find(unit);
    if (!n || !n->building) return;
    art::Building b = *n->building;
    f(b);
    art::setBuilding(scene(), unit, b);
    if (!scene().find(node_)) node_ = unit;
}
void Window::unitControls() {
    const art::Id unit = scene().unitOf(node_);
    const art::Node* n = look().find(unit);
    if (!n || isLand(unit) || (node_ != unit && (n->jointed || scene().find(node_)->made))) return;   // con una mano o una puerta elegida, estos controles estorban
    heading(tr("Unido a"));
    if (n->parent) {
        note(ownerName(unit));
        button(tr("Soltar"), [this, unit] { edit("", [&] { scene().attach(unit, 0); }); rebuildProperties(); refresh(false); message(tr("Suelto: se queda donde estaba")); });
    }
    button(joining_ == unit ? tr("Haz clic en una pieza…") : tr("Unir con un clic"), [this, unit] { sitting_ = 0; joining_ = joining_ == unit ? 0 : unit; rebuildProperties(); message(joining_ ? tr(kHintJoin) : tr(kHintScene)); });
    if (n->body) button(sitting_ == unit ? tr("Haz clic en el asiento…") : tr("Sentar con un clic"), [this, unit] { joining_ = 0; sitting_ = sitting_ == unit ? 0 : unit; rebuildProperties(); message(sitting_ ? tr("Haz clic en la silla, el sofá o la cama, en el sitio donde quieres que se siente · Esc: cancelar") : tr(kHintScene)); });
    std::vector<std::string> names{tr("Elegir…")};
    std::vector<std::pair<art::Id, bool>> hands{{0, false}};
    for (const art::Node& q : scene().nodes()) {
        if (!q.body || scene().isAncestor(unit, q.id)) continue;
        for (const bool right : {true, false}) { names.push_back(q.name + (right ? tr(": mano derecha") : tr(": mano izquierda"))); hands.push_back({q.id, right}); }
    }
    if (hands.size() > 1) choice(tr("Poner en"), names, 0, [this, unit, hands](int i) {
        if (i <= 0) return;
        edit("", [&] { comic::placeInHand(scene(), unit, hands[size_t(i)].first, hands[size_t(i)].second); });
        node_ = unit;
        rebuildProperties();
        refresh(false);
        message(tr("En la mano. Para que la cierre, elige el personaje y «Mano derecha» o «Mano izquierda»"));
    });
    if (n->body) return;                               // las personas se miden en cm
    heading(tr("Tamaño"));
    spin(tr("Tamaño (%)"), n->size * 100, 1, 10000, 5, 0, [this, unit](double v) { scene().resize(unit, v / 100); });
}
Window::Drag Window::grabPiece(bool rotate) {
    const art::Rig* r = rig(node_);
    if (!r || rotate) return Drag::TurnNode;
    // Los detalles de la cara no se arrastran: se mueve la cabeza.
    while (const art::Node* n = look().find(node_)) {
        const art::Joint* j = r->joint(n->name);
        const bool face = !n->name.rfind("boca", 0) || !n->name.rfind("ceja", 0);
        if ((j && !face) || !n->parent || n->parent == scene().unitOf(node_)) break;
        node_ = n->parent;
    }
    const std::string& name = scene().find(node_)->name;
    if (r->chainOf(name)) return Drag::ReachNode;
    return name == r->hips && !r->pinned.empty() ? Drag::HipsNode : Drag::TurnNode;
}
void Window::dragPiece(View& v, const art::Camera& cam, int w, int h, double x0, double y0, double x1, double y1) {
    const art::Rig* r = rig(node_);
    if (v.drag == Drag::TurnNode || (!r && v.drag != Drag::SlideNode)) {
        turnNode(cam, w, h, x0, y0, x1, y1);
        if (r && limits_) art::limitJoint(scene(), node_, *r);
        return;
    }
    // La pieza sigue al ratón en un plano paralelo a la pantalla.
    const Vec3 at = scene().worldMatrix(node_).translation(), s = art::projectPoint(cam, w, h, at);
    const Vec3 side = art::projectPoint(cam, w, h, at + cam.pose.rot.rotate({0.1, 0, 0}));
    const double k = std::fabs(side.x - s.x) / 0.1;  // píxeles por metro a esa distancia
    if (k < 1e-6) return;
    const Vec3 d = cam.pose.rot.rotate({(x1 - x0) / k, -(y1 - y0) / k, 0});
    if (v.drag == Drag::SlideNode) {
        art::Node* n = scene().find(node_);
        n->local.pos = n->local.pos + (n->parent ? scene().worldMatrix(n->parent).rigidInverse().rotate(d) : d);
        return;
    }
    const art::Id root = scene().unitOf(node_);
    if (v.drag == Drag::HipsNode) { art::moveHips(scene(), root, *r, d, limits_); return; }
    // El objetivo parte de donde se pulsó, no de donde quedó la mano: así no se
    // atasca al volver desde fuera de su alcance.
    if (!v.aiming) { v.aim = at; v.aiming = true; }
    v.aim = v.aim + d;
    art::reach(scene(), root, *r, *r->chainOf(scene().find(node_)->name), v.aim, limits_);
}
// Gira la pieza en el plano de la vista, alrededor de su articulación.
void Window::turnNode(const art::Camera& cam, int w, int h, double x0, double y0, double x1, double y1) {
    if (!scene().find(node_)) return;
    const art::Id what = whole(node_);
    const Vec3 o = art::projectPoint(cam, w, h, scene().worldMatrix(what).translation());
    if (std::hypot(x0 - o.x, y0 - o.y) < 3 || std::hypot(x1 - o.x, y1 - o.y) < 3) return;  // sobre el eje no hay ángulo
    const double a = art::det::atan2(o.y - y1, x1 - o.x) - art::det::atan2(o.y - y0, x0 - o.x);
    scene().rotateWorld(what, cam.pose.rot.rotate({0, 0, 1}), a);
}
void Window::dragEnd(View& v, GdkModifierType mods) {
    const Drag d = v.drag;
    v.drag = Drag::None;
    if (std::exchange(openOnRelease_, false) && !v.moved) {
        if (panel() && panel()->blank()) sceneMenu(v.startX, v.startY); else enterScene();
        return;
    }
    if (inScene_ && panel() && !v.moved && (v.kind == Main ? d == Drag::Orbit || d == Drag::TurnNode : v.drill)) {
        // Clic sin mover: primero el conjunto y, si ya estaba elegido, la pieza.
        const art::Id hit = v.pressed, root = hit ? art::groupOf(scene(), hit) : 0;
        const bool same = hit && node_ && art::groupOf(scene(), node_) == root;
        const art::Id unit = hit ? scene().unitOf(hit) : 0;
        const art::Id opening = art::openingOf(scene(), hit);
        if (mods & GDK_CONTROL_MASK) node_ = selectable(hit);
        else if (!same) node_ = root;
        else if (scene().unitOf(node_) != unit) node_ = unit;   // el personaje o lo que lleva, como un todo
        else node_ = isPiece(hit) ? hit : opening && opening != node_ ? opening : unit;
        message(!node_ ? tr(kHintScene) : art::openingOf(scene(), node_) ? tr(kHintOpening) : isPiece(node_) ? tr(kHintPiece) : heldBy(node_) ? tr(kHintHeld) : scene().find(root)->jointed ? tr(kHintNode) : tr(kHintObject));
        rebuildProperties();
        gtk_widget_queue_draw(v.area);
        for (View& o : view_) gtk_widget_queue_draw(o.area);
    } else if (d == Drag::PanPlan && !v.moved && v.pressed == 0 && node_) {      // clic en el vacío del plano
        node_ = 0;
        rebuildProperties();
        for (View& o : view_) gtk_widget_queue_draw(o.area);
    } else if (v.moved && d != Drag::Scroll && d != Drag::PanPlan) {
        rebuildProperties();
        refresh(false);
    }
}
void Window::doubleClick(double x, double y) {
    if (inScene_ || drawing_ || sketching_ || shelf_) return;
    const comic::Vec2 q = toPage(x, y);
    if (panel() && panel()->contains(q)) openOnRelease_ = true;  // al soltar, para no seleccionar nada dentro
}
void Window::scroll(View& v, double dy) {
    if (shelf_ && !inScene_) return;
    const double f = std::pow(1.12, dy);
    if (v.kind != Main) {           // lo que hay bajo el ratón no se mueve
        const art::Point2 at = planFrame(v.kind).toPlan(v.mouseX, v.mouseY);
        const double was = sideHeight_;
        sideHeight_ = std::clamp(sideHeight_ * f, 0.3, 2000.0);
        const double k = sideHeight_ / was;
        const art::Point2 c = planFrame(v.kind).center;
        movePlanCenter(v.kind, {at.x + (c.x - at.x) * k, at.y + (c.y - at.y) * k});
        return;
    }
    if (inScene_ && panel()) {
        const Vec3 t = panel()->target;
        edit("dolly", [&] {
            Vec3 d = panel()->camera.pose.pos - t;
            if (art::length(d) * f > 0.2 && art::length(d) * f < 500) panel()->camera.pose.pos = t + d * f;
        });
        refresh(true);
        return;
    }
    fit_ = sketchFit_ = false;
    const comic::Vec2 q = toPage(v.mouseX, v.mouseY);
    scale_ = std::clamp(scale_ / f, 0.3, 40.0);
    ox_ = v.mouseX - q.x * scale_; oy_ = v.mouseY - q.y * scale_;
    refresh(true);
}
bool Window::key(unsigned k) {
    if (drawing_ && (k == GDK_KEY_Return || k == GDK_KEY_KP_Enter)) { guarded([&] { addShape("finish"); }); return true; }
    if (sketching_ && sketchKey(k)) return true;
    if (k == GDK_KEY_Escape) {
        if (shelf_) gtk_window_close(GTK_WINDOW(win_));
        else if (sketching_) leaveSketch();
        else if (joining_ || sitting_) { joining_ = sitting_ = 0; rebuildProperties(); message(tr(kHintScene)); }
        else if (drawing_) { drawing_ = false; polygon_.clear(); message(tr(kHintPage)); refresh(false); }
        else leaveScene();
        return true;
    }
    GtkWidget* focus = gtk_window_get_focus(GTK_WINDOW(win_));
    if (k == GDK_KEY_Delete && !(focus && (GTK_IS_EDITABLE(focus) || GTK_IS_TEXT_VIEW(focus)))) { gtk_widget_activate_action(win_, "win.delete", nullptr); return true; }
    return false;
}
void Window::selectText(int i) { select(-1); text_ = i; }
void Window::selectPicture(int i) { select(-1); picture_ = i; }
void Window::select(int i) { sketching_ = false; pen_.reset(); panel_ = i; other_ = text_ = picture_ = -1; node_ = 0; rebuildProperties(); gtk_widget_queue_draw(view_[Main].area); }
void Window::enterScene() {
    if (!panel() || panel()->blank()) return;
    sketching_ = false;
    inScene_ = true;
    node_ = 0;
    planScene_ = UINT32_MAX;                 // se vuelve a encuadrar el plano
    if (view_[Main].image) { cairo_surface_destroy(view_[Main].image); view_[Main].image = nullptr; }
    reload();
    message(tr(kHintScene));
}
void Window::leaveScene() {
    if (inScene_ && view_[Main].image) { cairo_surface_destroy(view_[Main].image); view_[Main].image = nullptr; }
    inScene_ = false;
    node_ = 0;
    reload();
    message(tr(kHintPage));
}

// ---------------------------------------------------------------- documento
void Window::message(const std::string& s) { gtk_label_set_text(GTK_LABEL(status_), s.c_str()); }
void Window::guarded(const std::function<void()>& f) {
    try { f(); } catch (const std::exception& e) { message(std::string("⚠ ") + e.what()); }
}
void Window::edit(const char* k, const std::function<void()>& f) {
    // Los cambios seguidos de un mismo control cuentan como uno al deshacer.
    const gint64 now = g_get_monotonic_time();
    const bool join = *k && lastEdit_ == k && now - lastEditTime_ < 1200000;
    const comic::Comic before = comic_;
    try { f(); } catch (...) { comic_ = before; throw; }
    if (!join) history_.push(before);
    lastEdit_ = k;
    lastEditTime_ = now;
    touch();
    updateTitle();
}
void Window::changed(bool quick) { refresh(quick); }
void Window::reload() {
    if (shelf_) { rebuildProperties(); refresh(false); return; }
    page_ = std::min(page_, comic_.pages.size() - 1);
    if (!panel()) panel_ = -1;
    if (!panel()) sketching_ = false;
    pen_.reset();
    pending_.clear();
    findReviews();
    if (!panel() || panel()->blank()) inScene_ = false;
    if (!text()) text_ = -1;
    if (!picture()) picture_ = -1;
    if (inScene_ && !scene().find(node_)) node_ = 0;
    joining_ = sitting_ = 0;
    ++epoch_;
    if (!inScene_) { plan_.reset(); planScene_ = UINT32_MAX; }
    else if (planScene_ != panel()->scene) {
        plan_.reset();
        planScene_ = panel()->scene;
        planCenter_ = panel()->target;
        sideHeight_ = std::clamp(art::length(panel()->camera.pose.pos - panel()->target), 3.0, 40.0);
    }
    planWait_ = inScene_;
    gtk_widget_set_visible(views_, inScene_);
    gtk_widget_set_visible(place_, inScene_);
    gtk_widget_set_visible(pageScroll_, !inScene_);
    gtk_widget_set_visible(pagesTitle_, !inScene_);
    gtk_widget_set_vexpand(pageScroll_, !inScene_);
    rebuildPages();
    rebuildProperties();
    updateTitle();
    refresh(inScene_ || visited_.insert(page_).second);      // se ve enseguida en borrador y después completa
}
void Window::updateTitle() {
    if (shelf_) return;
    const std::string name = !comic_.project.title.empty() ? comic_.project.title : file_.empty() ? tr("Sin título") : art::pathToUtf8(file_.stem());
    gtk_window_set_title(GTK_WINDOW(win_), ((dirty_ ? "● " : "") + name + " — " + kAppName).c_str());
}
void Window::setDocument(comic::Comic c, art::fs::path f) {
    comic_ = std::move(c);
    file_ = std::move(f);
    history_.clear();
    lastEdit_.clear();
    dirty_ = inScene_ = drawing_ = sketching_ = false;
    forgetRescue();
    polygon_.clear();
    fit_ = true;
    planScene_ = UINT32_MAX;
    visited_.clear();
    page_ = comic_.pages.size() > 1 ? 1 : 0;
    panel_ = other_ = text_ = picture_ = -1;
    node_ = 0;
    reload();
    message(tr(kHintPage));
}
void Window::newComic() { setDocument(comic::Comic::create(defaultFormat()), {}); }
void Window::open(const art::fs::path& f) { guarded([&] { comic::Comic c = comic::load(f); comic::completeHair(c, lib_); setDocument(std::move(c), f); }); }
void Window::ifSaved(std::function<void()> next) {
    if (!dirty_) { next(); return; }
    GtkAlertDialog* d = gtk_alert_dialog_new("%s", tr("¿Guardar los cambios?"));
    gtk_alert_dialog_set_detail(d, tr("Si no los guardas, se perderán."));
    const char* labels[] = {tr("Cancelar"), tr("No guardar"), tr("Guardar"), nullptr};
    gtk_alert_dialog_set_buttons(d, labels);
    gtk_alert_dialog_set_cancel_button(d, 0);
    gtk_alert_dialog_set_default_button(d, 2);
    using C = std::pair<Window*, std::function<void()>>;
    gtk_alert_dialog_choose(d, GTK_WINDOW(win_), nullptr, [](GObject* o, GAsyncResult* r, gpointer p) {
        const std::unique_ptr<C> c(static_cast<C*>(p));
        const int b = gtk_alert_dialog_choose_finish(GTK_ALERT_DIALOG(o), r, nullptr);
        if (b == 1) c->second();
        if (b == 2) c->first->save(false, c->second);
    }, new C{this, std::move(next)});
    g_object_unref(d);
}
void Window::chooseFile(bool saving, const char* title, const std::string& name, std::function<void(art::fs::path)> f, std::vector<const char*> kinds) {
    GtkFileDialog* d = gtk_file_dialog_new();
    if (!kinds.empty()) {
        GtkFileFilter* only = gtk_file_filter_new();
        std::string label;
        for (const char* k : kinds) { gtk_file_filter_add_suffix(only, k); label += std::string(label.empty() ? "" : ", ") + "." + k; }
        gtk_file_filter_set_name(only, label.c_str());
        GListStore* l = g_list_store_new(GTK_TYPE_FILE_FILTER);
        g_list_store_append(l, only);
        gtk_file_dialog_set_filters(d, G_LIST_MODEL(l));
        g_object_unref(l);
        g_object_unref(only);
    }
    gtk_file_dialog_set_title(d, title);
    if (!name.empty()) gtk_file_dialog_set_initial_name(d, name.c_str());
    using C = std::function<void(GFile*)>;
    auto* c = new C{[this, f = std::move(f)](GFile* g) {
        if (!g) return;
        char* path = g_file_get_path(g);
        if (path) guarded([&] { f(art::pathFromUtf8(path)); });
        g_free(path);
        g_object_unref(g);
    }};
    if (saving) gtk_file_dialog_save(d, GTK_WINDOW(win_), nullptr, [](GObject* o, GAsyncResult* r, gpointer p) {
        const std::unique_ptr<C> k(static_cast<C*>(p));
        (*k)(gtk_file_dialog_save_finish(GTK_FILE_DIALOG(o), r, nullptr));
    }, c);
    else gtk_file_dialog_open(d, GTK_WINDOW(win_), nullptr, [](GObject* o, GAsyncResult* r, gpointer p) {
        const std::unique_ptr<C> k(static_cast<C*>(p));
        (*k)(gtk_file_dialog_open_finish(GTK_FILE_DIALOG(o), r, nullptr));
    }, c);
    g_object_unref(d);
}
void Window::save(bool as, std::function<void()> next) {
    const auto write = [this, next](art::fs::path p) {
        if (p.extension().empty()) p += ".comic";
        comic::save(comic_, p);
        file_ = p;
        dirty_ = false;
        forgetRescue();
        updateTitle();
        message(tr("Guardado en ") + art::pathToUtf8(p));
        if (next) next();
    };
    if (as || file_.empty()) chooseFile(true, tr("Guardar cómic"), (comic_.project.title.empty() ? "comic" : comic_.project.title) + ".comic", write);
    else guarded([&] { write(file_); });
}
void Window::exportTo(const std::string& what) {
    if (exporting_) throw std::runtime_error(tr("ya hay una exportación en curso"));
    const bool vec = what.rfind("vec", 0) == 0, pdf = vec || what.rfind("pdf", 0) == 0;
    const int dpi = std::atoi(what.c_str() + 4);
    const bool bleed = what.back() == '1';
    chooseFile(true, tr("Exportar"), (comic_.project.title.empty() ? "comic" : comic_.project.title) + (pdf ? ".pdf" : ".cbz"), [this, vec, pdf, dpi, bleed](art::fs::path p) {
        if (p.extension().empty()) p += pdf ? ".pdf" : ".cbz";
        if (export_.joinable()) export_.join();
        int review = 0;
        for (const comic::Page& q : comic_.pages) for (const Panel& k : q.panels) review += comic::needsReview(comic_, k);
        exporting_ = true;
        cancelExport_ = false;
        const auto snap = std::make_shared<const comic::Comic>(comic_);
        const auto styles = res_;
        const auto say = [this](std::string s) {
            using C = std::pair<Window*, std::string>;
            // El dato de la fuente es la ventana: su destructor puede retirarla.
            auto* c = new C{this, std::move(s)};
            GSource* src = g_idle_source_new();
            g_source_set_callback(src, [](gpointer q) -> gboolean {
                auto* k = static_cast<C*>(q);
                if (!k->first->cancelExport_ || k->second[0] != 'P') k->first->message(k->second);
                return G_SOURCE_REMOVE;
            }, c, [](gpointer q) { delete static_cast<C*>(q); });
            g_source_attach(src, nullptr);
            g_source_unref(src);
        };
        export_ = std::thread([this, vec, pdf, dpi, bleed, p, snap, styles, say, review] {
            const comic::Progress progress = [&](size_t i, size_t n) {
                if (cancelExport_) return false;
                say(tr("Página ") + std::to_string(i + 1) + tr(" de ") + std::to_string(n) + "…");
                return true;
            };
            try {
                int raster = 0;
                const bool ok = vec ? comic::exportVectorPdf(*snap, styles, p, bleed, progress, &raster) : pdf ? comic::exportPdf(*snap, styles, p, dpi, bleed, progress) : comic::exportCbz(*snap, styles, p, dpi, progress);
                if (ok) say(tr("Exportado: ") + art::pathToUtf8(p) + (raster ? " · " + std::to_string(raster) + tr(" paneles con sombreado continuo van como imagen") : "") + (review ? " · ⚠ " + std::to_string(review) + tr(" paneles con retoques por revisar (menú Panel)") : ""));
                else say(tr("Exportación cancelada"));
            } catch (const std::exception& e) { say(std::string(tr("⚠ No se pudo exportar: ")) + e.what()); }
            exporting_ = false;
        });
    });
}
void Window::insertAsset(const std::string& ref) {
    if (!panel()) throw std::runtime_error(tr("selecciona antes el panel donde insertarlo"));
    if (panel()->blank()) startScene(0, 0);
    if (!inScene_) enterScene();
    // Si ese personaje ya sale en el cómic, se repite con su aspecto actual.
    const auto people = comic_.people();
    const bool known = std::any_of(people.begin(), people.end(), [&](const auto& p) { return p.key == ref; });
    edit("", [&] { node_ = known ? comic_.placePerson(ref, panel()->scene, *panel()) : comic::placeAsset(lib_, scene(), ref, *panel());
        if (!known) comic::frameRoom(scene(), node_, *panel()); });
    reload();
    message(tr("Arrástralo en las vistas de la derecha, o pulsa «Unir con un clic» para ponerlo sobre una pieza"));
}
void Window::addShape(const std::string& s) {
    Panel p;
    if (s == "finish") {
        if (polygon_.size() < 3) throw std::runtime_error(tr("marca al menos 3 puntos"));
        p = Panel::rectangle({0, 0, 1, 1});
        p.points = polygon_;
        const Rect b = p.box();
        if (b.w < 2 || b.h < 2) throw std::runtime_error(tr("la forma es demasiado pequeña"));
    } else {
        leaveScene();
        const std::string& kind = s;
        if (kind == "free") {
            drawing_ = true;
            polygon_.clear();
            message(tr("Marca los puntos con clics · Intro: terminar · Esc: cancelar"));
            return;
        }
        const double w = comic_.format.width * 0.45, h = comic_.format.height * 0.25;
        const Rect r{(comic_.format.width - w) / 2, (comic_.format.height - h) / 2, w, h};
        p = kind == "oval" ? Panel::oval(r) : kind == "triangle" ? Panel::triangle(r) : Panel::rectangle(r);
    }
    size_t at = 0;
    edit("", [&] { at = comic_.addPanel(page_, p); });
    drawing_ = false;
    polygon_.clear();
    select(int(at));
    reload();
    message(tr(kHintPage));
}
void Window::addText(const std::string& s) {
    using comic::Balloon;
    leaveScene();
    // Dentro del panel elegido o, si no hay, en el centro de la página.
    const Rect area = panel() ? panel()->box() : Rect{0, 0, comic_.format.width, comic_.format.height};
    const Balloon b = s == "speech" ? Balloon::Speech : s == "thought" ? Balloon::Thought : s == "shout" ? Balloon::Shout : s == "whisper" ? Balloon::Whisper : s == "caption" ? Balloon::Caption : Balloon::None;
    const double w = s == "title" ? comic_.format.width * 0.8 : std::min(area.w * 0.6, 40.0);
    comic::Text t = comic::Text::make(b, {area.x + (area.w - w) / 2, area.y + area.h * 0.08, w, 10});
    if (s == "title") { t.text = comic_.project.title.empty() ? tr("TÍTULO") : comic_.project.title; t.size = 64; t.lineWidth = 1.3; t.box.y = 14; }
    t.fit(*res_.fonts);
    t.tail = {t.box.x + t.box.w * 0.4, t.box.y + t.box.h + 9};
    edit("", [&] { page().texts.push_back(t); });
    selectText(int(page().texts.size()) - 1);
    refresh(false);
    message(tr("Escribe en el cuadro de la izquierda · arrastra el texto para moverlo y el punto naranja para apuntar la cola"));
}
std::vector<std::string> Window::sceneNames() const {
    std::vector<std::string> v;
    for (size_t i = 0; i < comic_.project.scenes.size(); ++i) v.push_back(std::to_string(i + 1) + ". " + comic_.project.scenes[i].name);
    return v;
}
void Window::startScene(int how, int from) {
    if (how == 1 || how == 2)
        if (from < 0 || size_t(from) >= comic_.project.scenes.size()) return;
    const size_t p = size_t(panel_);
    edit("", [&] {
        if (how == 0) comic_.newScene(page_, p);
        else if (how == 1) comic_.useScene(page_, p, uint32_t(from));
        else if (how == 2) comic_.copyScene(page_, p, uint32_t(from));
        else comic_.clearScene(page_, p);
    });
    if (how == 0) {
        enterScene();
        message(tr("Escena vacía: usa los botones de «Añadir a la escena», a la izquierda"));
    } else if (inScene_) leaveScene();
    else reload();
}
// Menú emergente para elegir la escena de un panel. Sin coordenadas, en su centro.
void Window::sceneMenu(double x, double y) {
    const Rect b = panel()->box();
    if (x < 0) { x = ox_ + (b.x + b.w / 2) * scale_; y = oy_ + (b.y + b.h / 2) * scale_; }
    GMenu* m = g_menu_new();
    g_menu_append(m, tr("Escena nueva"), "win.new-scene");
    const std::vector<std::string> names = sceneNames();
    if (!names.empty())
        for (const auto& [title, act] : {std::pair{tr("Usar una existente"), "win.use-scene"}, std::pair{tr("Copiar una existente"), "win.copy-from"}}) {
            GMenu* s = g_menu_new();
            for (size_t i = 0; i < names.size(); ++i) {
                GMenuItem* it = g_menu_item_new(names[i].c_str(), nullptr);
                g_menu_item_set_action_and_target(it, act, "s", std::to_string(i).c_str());
                g_menu_append_item(s, it);
                g_object_unref(it);
            }
            g_menu_append_submenu(m, title, G_MENU_MODEL(s));
            g_object_unref(s);
        }
    GtkWidget* pop = gtk_popover_menu_new_from_model(G_MENU_MODEL(m));
    g_object_unref(m);
    gtk_widget_set_parent(pop, gtk_widget_get_first_child(win_));
    graphene_point_t at;
    const graphene_point_t in = GRAPHENE_POINT_INIT(float(x), float(y));
    if (!gtk_widget_compute_point(view_[Main].area, gtk_widget_get_first_child(win_), &in, &at)) at = in;
    const GdkRectangle r{int(at.x), int(at.y), 1, 1};
    gtk_popover_set_pointing_to(GTK_POPOVER(pop), &r);
    // Se destruye después de que la acción elegida se haya ejecutado.
    g_signal_connect(pop, "closed", G_CALLBACK(+[](GtkPopover* p, gpointer) {
        g_timeout_add(300, [](gpointer q) -> gboolean {
            if (gtk_widget_get_parent(GTK_WIDGET(q))) gtk_widget_unparent(GTK_WIDGET(q));
            g_object_unref(q);
            return G_SOURCE_REMOVE;
        }, g_object_ref(p));
    }), nullptr);
    gtk_popover_popup(GTK_POPOVER(pop));
}
void Window::note(const std::string& text) {
    GtkWidget* l = gtk_label_new(tr(text).c_str());
    gtk_label_set_wrap(GTK_LABEL(l), TRUE);
    gtk_label_set_max_width_chars(GTK_LABEL(l), 34);
    gtk_label_set_xalign(GTK_LABEL(l), 0);
    gtk_box_append(GTK_BOX(props_), l);
}
comic::PageFormat Window::defaultFormat() const {
    try {
        std::error_code ec;
        if (art::fs::exists(settingsFile(), ec)) return comic::formatFromJson(art::Json::parse(art::readFile(settingsFile(), 1 << 20)));
    } catch (const std::exception& e) { g_warning("%s", e.what()); }
    return {};
}
void Window::saveDefaultFormat() {
    art::fs::create_directories(settingsFile().parent_path());
    art::writeFile(settingsFile(), comic::formatToJson(comic_.format).dump());
    message(tr("Los cómics nuevos usarán este formato"));
}

// ---------------------------------------------------------------- panel de propiedades
// Los textos fijos llegan ya traducidos; los de tablas y archivos (parámetros, nombres, grupos) se traducen aquí.
void Window::heading(const char* text) {
    GtkWidget* l = gtk_label_new(tr(text));
    gtk_widget_add_css_class(l, "heading");
    gtk_label_set_xalign(GTK_LABEL(l), 0);
    gtk_widget_set_margin_top(l, 8);
    gtk_box_append(GTK_BOX(props_), l);
}
GtkWidget* Window::row(const char* label, GtkWidget* w) {
    GtkWidget* b = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget* l = gtk_label_new(tr(label));
    gtk_label_set_xalign(GTK_LABEL(l), 0);
    gtk_widget_set_hexpand(l, TRUE);
    gtk_box_append(GTK_BOX(b), l);
    gtk_box_append(GTK_BOX(b), w);
    gtk_box_append(GTK_BOX(props_), b);
    return b;
}
void Window::spin(const char* label, double v, double lo, double hi, double step, int digits, std::function<void(double)> f) {
    GtkWidget* s = gtk_spin_button_new_with_range(lo, hi, step);
    gtk_spin_button_set_digits(GTK_SPIN_BUTTON(s), guint(digits));
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(s), v);
    gtk_editable_set_width_chars(GTK_EDITABLE(s), 7);
    onChange(s, "value-changed", [this, s, label = std::string(label), f = std::move(f)] {
        if (building_) return;
        guarded([&] { edit(label.c_str(), [&] { f(gtk_spin_button_get_value(GTK_SPIN_BUTTON(s))); }); refresh(true); });
    });
    row(label, s);
}
void Window::check(const char* label, bool v, std::function<void(bool)> f, bool rebuild) {
    GtkWidget* c = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(c), v);
    onNotify(c, "notify::active", [this, c, rebuild, f = std::move(f)] { guarded([&] { edit("", [&] { f(gtk_switch_get_active(GTK_SWITCH(c))); }); if (rebuild) rebuildProperties(); refresh(false); }); });
    row(label, c);
}
GtkWidget* Window::choice(const char* label, const std::vector<std::string>& items, int sel, std::function<void(int)> f) {
    GtkStringList* l = gtk_string_list_new(nullptr);
    for (const std::string& s : items) gtk_string_list_append(l, tr(s).c_str());
    GtkWidget* d = gtk_drop_down_new(G_LIST_MODEL(l), nullptr);
    gtk_widget_set_size_request(d, 160, -1);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(d), sel < 0 ? GTK_INVALID_LIST_POSITION : guint(sel));
    onNotify(d, "notify::selected", [this, d, f = std::move(f)] {
        const guint i = gtk_drop_down_get_selected(GTK_DROP_DOWN(d));
        if (!building_ && i != GTK_INVALID_LIST_POSITION) guarded([&] { f(int(i)); });
    });
    row(label, d);
    return d;
}
void Window::slider(const char* label, double v, double lo, double hi, double step, int digits, std::function<void(double)> f) {
    GtkWidget* s = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, lo, hi, step);
    gtk_scale_set_digits(GTK_SCALE(s), digits);
    gtk_scale_set_draw_value(GTK_SCALE(s), TRUE);
    gtk_scale_set_value_pos(GTK_SCALE(s), GTK_POS_RIGHT);
    gtk_widget_set_size_request(s, 170, -1);
    gtk_range_set_value(GTK_RANGE(s), v);
    onChange(s, "value-changed", [this, s, label = std::string(label), f = std::move(f)] {
        if (building_) return;
        guarded([&] { edit(label.c_str(), [&] { f(gtk_range_get_value(GTK_RANGE(s))); }); refresh(true); });
    });
    row(label, s);
}
void Window::section(const std::string& title, const std::function<void()>& fill) {
    GtkWidget* e = gtk_expander_new(tr(title).c_str());
    GtkWidget* in = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_set_margin_start(in, 8);
    gtk_expander_set_child(GTK_EXPANDER(e), in);
    gtk_expander_set_expanded(GTK_EXPANDER(e), open_.count(title) > 0);
    onNotify(e, "notify::expanded", [this, e, title] { if (gtk_expander_get_expanded(GTK_EXPANDER(e))) open_.insert(title); else open_.erase(title); });
    gtk_box_append(GTK_BOX(props_), e);
    GtkWidget* outer = props_;
    props_ = in;
    try { fill(); } catch (...) { props_ = outer; throw; }
    props_ = outer;
}
void Window::button(const char* label, std::function<void()> f) {
    GtkWidget* b = gtk_button_new_with_label(tr(label));
    onChange(b, "clicked", [this, f = std::move(f)] { guarded(f); });
    gtk_box_append(GTK_BOX(props_), b);
}
GtkWidget* Window::colorButton(art::Color c, std::function<void(art::Color)> f) {
    GtkWidget* b = gtk_color_dialog_button_new(gtk_color_dialog_new());
    gtk_color_dialog_set_with_alpha(gtk_color_dialog_button_get_dialog(GTK_COLOR_DIALOG_BUTTON(b)), FALSE);
    const GdkRGBA k{c.r / 255.f, c.g / 255.f, c.b / 255.f, 1};
    gtk_color_dialog_button_set_rgba(GTK_COLOR_DIALOG_BUTTON(b), &k);
    onNotify(b, "notify::rgba", [this, b, f = std::move(f)] {
        const GdkRGBA* q = gtk_color_dialog_button_get_rgba(GTK_COLOR_DIALOG_BUTTON(b));
        const auto u = [](float v) { return uint8_t(v * 255 + 0.5f); };
        const art::Color n{u(q->red), u(q->green), u(q->blue)};
        guarded([&] { edit("", [&] { f(n); }); refresh(false); });
    });
    return b;
}
void Window::color(const char* label, art::Color c, std::function<void(art::Color)> f) { row(label, colorButton(c, std::move(f))); }
void Window::rebuildPages() {
    building_ = true;
    while (GtkWidget* c = gtk_widget_get_first_child(pages_)) gtk_list_box_remove(GTK_LIST_BOX(pages_), c);
    for (size_t i = 0; i < comic_.pages.size(); ++i) {
        const comic::Page& p = comic_.pages[i];
        const std::string t = p.role == comic::Role::Cover ? tr("Portada") : p.role == comic::Role::Back ? tr("Contraportada") : tr("Página ") + std::to_string(i) + " · " + std::to_string(p.panels.size()) + (p.panels.size() == 1 ? tr(" panel") : tr(" paneles"));
        GtkWidget* l = gtk_label_new(t.c_str());
        gtk_label_set_xalign(GTK_LABEL(l), 0);
        gtk_widget_set_margin_start(l, 8); gtk_widget_set_margin_top(l, 3); gtk_widget_set_margin_bottom(l, 3);
        gtk_list_box_append(GTK_LIST_BOX(pages_), l);
    }
    gtk_list_box_select_row(GTK_LIST_BOX(pages_), gtk_list_box_get_row_at_index(GTK_LIST_BOX(pages_), int(page_)));
    // Las filas nuevas aún no tienen sitio: se muestra la elegida al recolocar la ventana.
    gtk_widget_add_tick_callback(pageScroll_, +[](GtkWidget*, GdkFrameClock*, gpointer q) -> gboolean {
        auto* w = static_cast<Window*>(q);
        GtkAdjustment* a = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(w->pageScroll_));
        const double each = gtk_adjustment_get_upper(a) / double(std::max<size_t>(1, w->comic_.pages.size()));
        gtk_adjustment_clamp_page(a, each * double(w->page_), each * double(w->page_ + 1));
        return G_SOURCE_REMOVE;
    }, this, nullptr);
    building_ = false;
}
// En Windows, GTK 4.24.1 y anteriores fallan si se destruye un campo de texto con
// el foco: su filtro de mensajes queda apuntando a memoria liberada.
void Window::releaseFocus() {
    GtkWidget* f = gtk_window_get_focus(GTK_WINDOW(win_));
    if (f && (gtk_widget_is_ancestor(f, props_) || gtk_widget_is_ancestor(f, place_))) gtk_window_set_focus(GTK_WINDOW(win_), nullptr);
}
// Si se vuelven a mostrar las propiedades de lo mismo, el panel se queda donde estaba.
void Window::keepScroll() {
    const std::array<const void*, 4> what{panel(), text(), picture(), reinterpret_cast<const void*>(uintptr_t(inScene_ * 2 + sketching_))};
    const bool same = what == shown_ && node_ == shownNode_;
    shown_ = what;
    shownNode_ = node_;
    GtkWidget* sc = gtk_widget_get_ancestor(props_, GTK_TYPE_SCROLLED_WINDOW);
    if (!sc) return;
    struct Back { double value; int tries; };
    auto* back = new Back{same ? gtk_adjustment_get_value(gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(sc))) : 0, 12};
    // La altura nueva se conoce al volver a dibujar.
    gtk_widget_add_tick_callback(sc, [](GtkWidget* s, GdkFrameClock*, gpointer d) -> gboolean {
        auto* b = static_cast<Back*>(d);
        GtkAdjustment* a = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(s));
        gtk_adjustment_set_value(a, b->value);
        return --b->tries > 0 && std::fabs(gtk_adjustment_get_value(a) - b->value) > 0.5 ? G_SOURCE_CONTINUE : b->tries > 8 ? G_SOURCE_CONTINUE : G_SOURCE_REMOVE;
    }, back, [](gpointer d) { delete static_cast<Back*>(d); });
}
void Window::rebuildProperties() {
    // Se aplaza: la petición puede venir de un control que vamos a destruir.
    g_idle_remove_by_data(this);
    g_idle_add([](gpointer p) -> gboolean {
        auto* w = static_cast<Window*>(p);
        w->releaseFocus();
        w->building_ = true;
        w->keepScroll();
        clearBox(w->props_);
        if (w->sketching_ && w->panel()) w->sketchProperties();
        else if (w->shelf_) w->shelfProperties();
        else if (w->inScene_ && w->panel()) w->sceneProperties();
        else if (w->text()) w->textProperties();
        else if (w->picture()) w->pictureProperties();
        else if (w->panel()) w->panelProperties();
        else w->pageProperties();
        clearBox(w->place_);
        w->placeSpin_.fill(nullptr);
        if (w->inScene_ && w->panel() && !w->shelf_) w->placeProperties();
        w->building_ = false;
        return G_SOURCE_REMOVE;
    }, this);
}
void Window::pageProperties() {
    heading(tr("Cómic"));
    const auto text = [this](const char* label, const std::string& v, std::function<void(std::string)> f) {
        GtkWidget* e = gtk_entry_new();
        gtk_editable_set_text(GTK_EDITABLE(e), v.c_str());
        onChange(e, "changed", [this, e, label = std::string(label), f = std::move(f)] {
            guarded([&] { edit(label.c_str(), [&] { f(gtk_editable_get_text(GTK_EDITABLE(e))); }); });
        });
        row(label, e);
    };
    text(tr("Título"), comic_.project.title, [this](std::string s) { comic_.project.title = s; });
    text(tr("Autor"), comic_.project.author, [this](std::string s) { comic_.project.author = s; });
    std::vector<std::string> keys, names;
    int sel = 0;
    for (const auto& [k, s] : res_.styles) { if (k == comic_.style) sel = int(keys.size()); keys.push_back(k); names.push_back(s.name); }
    choice(tr("Estilo general"), names, sel, [this, keys](int i) { edit("", [&] { comic_.style = keys[size_t(i)]; }); refresh(false); });
    heading(tr("Formato de página (mm)"));
    std::vector<std::string> formats;
    sel = -1;
    for (const comic::PageFormat& f : comic::formatPresets()) { if (f.name == comic_.format.name) sel = int(formats.size()); formats.push_back(f.name); }
    formats.push_back(tr("Personalizado"));
    if (sel < 0) sel = int(formats.size()) - 1;
    GtkWidget* preset = choice(tr("Plantilla"), formats, sel, [this](int i) {
        if (size_t(i) >= comic::formatPresets().size()) return;
        edit("", [&] { comic_.setFormat(comic::formatPresets()[size_t(i)]); });
        reload();
    });
    const guint custom = guint(formats.size()) - 1;
    const auto dim = [this, preset, custom](const char* l, double comic::PageFormat::*m, double lo, double hi) {
        spin(l, comic_.format.*m, lo, hi, 1, 2, [this, m, preset, custom](double v) {
            comic::PageFormat f = comic_.format;
            f.*m = v;
            f.name = "Personalizado";
            comic_.setFormat(f);
            gtk_drop_down_set_selected(GTK_DROP_DOWN(preset), custom);
        });
    };
    dim(tr("Ancho"), &comic::PageFormat::width, 20, 1000);
    dim(tr("Alto"), &comic::PageFormat::height, 20, 3000);
    dim(tr("Margen"), &comic::PageFormat::margin, 0, 200);
    dim(tr("Sangrado"), &comic::PageFormat::bleed, 0, 20);
    spin(tr("Separación"), comic_.format.gutter, 0, 50, 0.5, 2, [this](double v) { comic_.format.gutter = v; });
    button(tr("Usar en los cómics nuevos"), [this] { saveDefaultFormat(); });
    heading(tr("Distribución en tabla"));
    auto rows = std::make_shared<int>(2), cols = std::make_shared<int>(2);
    for (const auto& [l, v] : {std::pair{tr("Filas"), rows}, std::pair{tr("Columnas"), cols}}) {
        GtkWidget* s = gtk_spin_button_new_with_range(1, 12, 1);
        gtk_spin_button_set_value(GTK_SPIN_BUTTON(s), 2);
        onChange(s, "value-changed", [s, v = v] { *v = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(s)); });
        row(l, s);
    }
    button(tr("Aplicar a esta página"), [this, rows, cols] {
        const auto cells = comic_.grid(*rows, *cols);
        int gone = 0;
        edit("", [&] { gone = comic_.applyGrid(page_, cells); });
        reload();
        if (gone) message(tr("Se quitaron ") + std::to_string(gone) + tr(" paneles que no cabían. Ctrl+Z los recupera."));
    });
}
void Window::processPage() {
    const size_t from = page_;
    const size_t which = size_t(panel_);
    leaveScene();
    edit("", [&] { page_ = comic_.addProcessPage(from, which); });
    select(-1);
    reload();
    message(tr("Página de proceso añadida: construcción, boceto, línea y versión definitiva"));
}
// ---------------------------------------------------------------- dibujo a mano
namespace {
struct Sample { double x, y, pressure; };
// Todas las posiciones desde el último aviso: GTK junta varias en cada fotograma.
std::vector<Sample> samples(GtkEventController* c, double x, double y) {
    std::vector<Sample> out;
    GdkEvent* e = gtk_event_controller_get_current_event(c);
    if (!e) return {{x, y, -1}};
    GdkDeviceTool* tool = gdk_event_get_device_tool(e);
    GdkDevice* dev = gdk_event_get_device(e);
    const bool pen = (tool && gdk_device_tool_get_tool_type(tool) != GDK_DEVICE_TOOL_TYPE_MOUSE) || (dev && gdk_device_get_source(dev) == GDK_SOURCE_PEN);
    double ex = 0, ey = 0, p = -1;
    gdk_event_get_position(e, &ex, &ey);
    if (gdk_event_get_event_type(e) == GDK_MOTION_NOTIFY) {
        guint n = 0;
        GdkTimeCoord* h = gdk_event_get_history(e, &n);
        for (guint i = 0; i < n; ++i) {
            if (!(h[i].flags & GDK_AXIS_FLAG_X) || !(h[i].flags & GDK_AXIS_FLAG_Y)) continue;
            out.push_back({x + h[i].axes[GDK_AXIS_X] - ex, y + h[i].axes[GDK_AXIS_Y] - ey,
                           pen && (h[i].flags & GDK_AXIS_FLAG_PRESSURE) ? h[i].axes[GDK_AXIS_PRESSURE] : -1});
        }
        g_free(h);
    }
    if (!pen || !gdk_event_get_axis(e, GDK_AXIS_PRESSURE, &p)) p = -1;
    out.push_back({x, y, p});
    return out;
}
}  // namespace
void Window::findReviews() {
    review_.clear();
    for (size_t i = 0; i < page().panels.size(); ++i) if (comic::needsReview(comic_, page().panels[i])) review_.insert(i);
}
void Window::markReviewed() {
    edit("", [&] { panel()->sketch.seen = comic::sceneKey(comic_, *panel()); });
    findReviews();
    rebuildProperties();
    gtk_widget_queue_draw(view_[Main].area);
    message(tr("Retoque revisado"));
}
void Window::nextReview() {
    const size_t n = comic_.pages.size();
    for (size_t k = 0; k <= n; ++k) {  // empieza después del panel elegido y da la vuelta
        const size_t pg = (page_ + k) % n;
        for (size_t i = k == 0 ? size_t(panel_ + 1) : 0; i < comic_.pages[pg].panels.size(); ++i) {
            if (!comic::needsReview(comic_, comic_.pages[pg].panels[i])) continue;
            leaveScene();
            page_ = pg;
            select(int(i));
            reload();
            message(tr("La escena de este panel cambió después del retoque: compruébalo y pulsa «Ya está revisado»"));
            return;
        }
    }
    message(tr("No hay retoques por revisar"));
}
void Window::fitPanel() {
    const int w = gtk_widget_get_width(view_[Main].area), h = gtk_widget_get_height(view_[Main].area);
    const Rect b = panel()->box();
    if (w < 100 || h < 100) return;
    fit_ = false;
    sketchFit_ = true;
    scale_ = std::clamp(std::min((w - 40) / b.w, (h - 40) / b.h), 0.3, 40.0);
    ox_ = w / 2.0 - (b.x + b.w / 2) * scale_;
    oy_ = h / 2.0 - (b.y + b.h / 2) * scale_;
}
void Window::enterSketch() {
    if (!panel()) return;
    if (inScene_) leaveScene();
    sketching_ = true;
    picking_ = false;
    text_ = picture_ = other_ = -1;
    layer_ = std::min(layer_, panel()->sketch.layers.empty() ? size_t(0) : panel()->sketch.layers.size() - 1);
    fitPanel();
    gtk_widget_grab_focus(view_[Main].area);
    rebuildProperties();
    refresh(false);
    message(tr(kHintSketch));
}
void Window::leaveSketch() {
    sketching_ = false;
    pen_.reset();
    fit_ = true;
    reload();
    message(tr(kHintPage));
}
void Window::pickColor(View& v, double x, double y) {
    picking_ = false;
    if (!v.image) return;
    const Rect full = comic_.fullPage();
    const int iw = cairo_image_surface_get_width(v.image), ih = cairo_image_surface_get_height(v.image);
    const int px = int((x - ox_ - full.x * scale_) / (full.w * scale_) * iw), py = int((y - oy_ - full.y * scale_) / (full.h * scale_) * ih);
    if (px < 0 || py < 0 || px >= iw || py >= ih) return;
    cairo_surface_flush(v.image);
    const uint32_t q = *reinterpret_cast<const uint32_t*>(cairo_image_surface_get_data(v.image) + py * cairo_image_surface_get_stride(v.image) + px * 4);
    ink_ = {uint8_t(q >> 16), uint8_t(q >> 8), uint8_t(q)};
    if (tools_[size_t(tool_)].kind == comic::Stroke::Kind::Erase) tool_ = 1;
    rebuildProperties();
    gtk_widget_queue_draw(v.area);
    message(tr("Color tomado. Sigue dibujando con él"));
}
bool Window::penDown(View& v, GtkEventController* c, double x, double y, unsigned button) {
    if (!sketching_ || v.kind != Main || button != 1 || !panel()) return false;
    v.startX = x; v.startY = y;
    v.drag = Drag::None;
    gtk_widget_grab_focus(v.area);
    if (picking_ || (gtk_event_controller_get_current_event_state(c) & (GDK_CONTROL_MASK | GDK_ALT_MASK))) { pickColor(v, x, y); return true; }
    const comic::Sketch& s = panel()->sketch;
    if (layer_ < s.layers.size() && !comic::shown(*panel(), s.layers[layer_])) {
        message(s.layers[layer_].visible ? tr("⚠ Esta capa no se ve en esta fase del dibujo: activa «Ver también en el boceto»") : tr("⚠ La capa está oculta"));
        return true;
    }
    Tool t = tools_[size_t(tool_)];
    GdkEvent* e = gtk_event_controller_get_current_event(c);
    GdkDeviceTool* tip = e ? gdk_event_get_device_tool(e) : nullptr;
    if (tip && gdk_device_tool_get_tool_type(tip) == GDK_DEVICE_TOOL_TYPE_ERASER) t = tools_[4];  // la goma del lápiz
    comic::Stroke base;
    base.kind = penKind_ = t.kind;
    base.color = ink_; base.width = t.width; base.opacity = t.opacity;
    comic::Pen::Options o;
    o.smooth = smooth_; o.thin = t.thin;
    o.taper = taper_ && t.thin < 1 && t.kind == comic::Stroke::Kind::Line;
    o.grain = std::clamp(1.5 / scale_, 0.03, 0.2);
    pen_.emplace(base, o);
    penMove(v, c, x, y);
    return true;
}
void Window::penMove(View& v, GtkEventController* c, double x, double y) {
    if (!pen_) return;
    v.mouseX = x; v.mouseY = y;
    if (gtk_event_controller_get_current_event_state(c) & GDK_SHIFT_MASK) pen_->straight(toPage(x, y), samples(c, x, y).back().pressure);
    else for (const Sample& s : samples(c, x, y)) pen_->add(toPage(s.x, s.y), s.pressure);
    gtk_widget_queue_draw(v.area);
}
void Window::penUp() {
    if (!pen_ || !panel()) return;
    const comic::Pen pen = *std::exchange(pen_, std::nullopt);
    guarded([&] {
        Panel& p = *panel();
        const bool erase = penKind_ == comic::Stroke::Kind::Erase;
        if (erase && (layer_ >= p.sketch.layers.size() || p.sketch.layers[layer_].strokes.empty())) {
            message(tr("La goma borra lo dibujado a mano en esta capa. Para tapar la escena, toma un color con Ctrl + clic y píntalo encima"));
            gtk_widget_queue_draw(view_[Main].area);
            return;
        }
        const comic::Stroke s = pen.stroke(comic::placement(p.sketch, p.box()));
        const bool first = p.sketch.layers.empty();
        edit("", [&] {
            if (first) { p.sketch.layers.push_back({tr("Capa 1"), true, p.draft.stage >= comic::Stage::Sketch, {}}); layer_ = 0; }
            comic::addStroke(comic_, p, layer_, s);
        });
        if (first) rebuildProperties();
        pending_.push_back({s, 0});
        const std::string device = pen.pressed() ? tr("Lápiz con presión detectado") : tr("Ratón o lápiz sin presión: las puntas se afinan solas");
        if (device != device_) { device_ = device; message(device_); }
        refresh(false);
    });
}
void Window::drawSketch(View& v, cairo_t* cr) {
    const Panel& p = *panel();
    const auto trace = [&] {
        for (const comic::Vec2& a : comic::outline(p)) cairo_line_to(cr, ox_ + a.x * scale_, oy_ + a.y * scale_);
        cairo_close_path(cr);
    };
    // Lo de fuera del panel queda atenuado: ahí no se dibuja.
    cairo_save(cr);
    cairo_set_fill_rule(cr, CAIRO_FILL_RULE_EVEN_ODD);
    cairo_rectangle(cr, 0, 0, gtk_widget_get_width(v.area), gtk_widget_get_height(v.area));
    trace();
    cairo_set_source_rgba(cr, 0.36, 0.37, 0.40, 0.55);
    cairo_fill(cr);
    cairo_restore(cr);
    cairo_save(cr);
    trace();
    cairo_clip(cr);
    const comic::Placement at = comic::placement(p.sketch, p.box());
    const bool gray = p.draft.stage < comic::Stage::Sketch && comic::monochrome(comic_, p, res_.styles);
    const auto show = [&](const comic::Stroke& s) {
        const comic::Shape q = comic::strokeShape(s, at);
        for (const auto& l : q.lines) {
            for (const comic::Vec2& a : l) cairo_line_to(cr, ox_ + a.x * scale_, oy_ + a.y * scale_);
            cairo_close_path(cr);
        }
        const art::Color c = gray ? comic::toGray(s.color) : s.color;
        if (s.kind == comic::Stroke::Kind::Erase) cairo_set_source_rgba(cr, 1, 0.75, 0.85, 0.6);
        else cairo_set_source_rgba(cr, c.r / 255.0, c.g / 255.0, c.b / 255.0, s.opacity);
        cairo_fill(cr);
    };
    for (const auto& [s, n] : pending_) show(s);
    if (pen_) show(pen_->stroke(at));
    cairo_restore(cr);
    trace();
    cairo_set_source_rgb(cr, 0.95, 0.5, 0.05); cairo_set_line_width(cr, 2); cairo_stroke(cr);
    // Tamaño de la punta
    if (v.mouseX < 0) return;
    const Tool& t = tools_[size_t(tool_)];
    const double r = picking_ || t.kind == comic::Stroke::Kind::Area ? 4 : std::max(1.5, t.width * scale_ / 2);
    for (int i = 0; i < 2; ++i) {
        cairo_arc(cr, v.mouseX, v.mouseY, r + i, 0, 2 * G_PI);
        cairo_set_source_rgba(cr, i, i, i, 0.8); cairo_set_line_width(cr, 1); cairo_stroke(cr);
    }
}
bool Window::sketchKey(unsigned k) {
    GtkWidget* focus = gtk_window_get_focus(GTK_WINDOW(win_));
    if (focus && (GTK_IS_EDITABLE(focus) || GTK_IS_TEXT_VIEW(focus))) return false;
    const std::string keys = "ptrfg";
    const guint32 u = gdk_keyval_to_unicode(gdk_keyval_to_lower(k));
    double& w = tools_[size_t(tool_)].width;
    if (u == 'c') picking_ = true;
    else if (u == '+') w = std::min(w * 1.2, 60.0);
    else if (u == '-') w = std::max(w / 1.2, 0.05);
    else if (u && u < 128 && keys.find(char(u)) != std::string::npos) { tool_ = int(keys.find(char(u))); picking_ = false; }
    else return false;
    rebuildProperties();
    gtk_widget_queue_draw(view_[Main].area);
    return true;
}
void Window::sketchProperties() {
    const Panel& p = *panel();
    heading((tr("Dibujo a mano · panel ") + std::to_string(panel_ + 1)).c_str());
    if (review_.count(size_t(panel_))) {
        note(tr("⚠ La escena o la cámara han cambiado desde que hiciste el retoque. Compruébalo."));
        button(tr("Ya está revisado"), [this] { markReviewed(); });
    }
    GtkWidget* grid = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(grid), 4); gtk_grid_set_column_spacing(GTK_GRID(grid), 4);
    gtk_grid_set_column_homogeneous(GTK_GRID(grid), TRUE);
    const char* tips[] = {"P", "T", "R", tr("F: dibuja el contorno y se rellena"), tr("G: borra en esta capa"), tr("C, o Ctrl + clic: toma un color del dibujo")};
    for (int i = 0; i < 6; ++i) {
        GtkWidget* b = gtk_toggle_button_new_with_label(i < 5 ? tr(tools_[size_t(i)].name) : tr("Tomar color"));
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(b), i < 5 ? !picking_ && tool_ == i : picking_);
        gtk_widget_set_tooltip_text(b, tips[i]);
        onChange(b, "clicked", [this, i] {
            if (i < 5) tool_ = i;
            picking_ = i == 5;
            rebuildProperties();
            gtk_widget_queue_draw(view_[Main].area);
        });
        gtk_grid_attach(GTK_GRID(grid), b, i % 3, i / 3, 1, 1);
    }
    gtk_box_append(GTK_BOX(props_), grid);
    // Ajustes del lápiz: no forman parte del cómic ni se deshacen.
    const auto dial = [&](const char* label, double v, double lo, double hi, double step, int digits, std::function<void(double)> f) {
        GtkWidget* s = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, lo, hi, step);
        gtk_scale_set_digits(GTK_SCALE(s), digits);
        gtk_scale_set_draw_value(GTK_SCALE(s), TRUE);
        gtk_scale_set_value_pos(GTK_SCALE(s), GTK_POS_RIGHT);
        gtk_widget_set_size_request(s, 150, -1);
        gtk_range_set_value(GTK_RANGE(s), v);
        onChange(s, "value-changed", [s, f = std::move(f)] { f(gtk_range_get_value(GTK_RANGE(s))); });
        row(label, s);
    };
    Tool& t = tools_[size_t(tool_)];
    const bool erase = t.kind == comic::Stroke::Kind::Erase, area = t.kind == comic::Stroke::Kind::Area;
    if (!erase) {
        GtkWidget* b = gtk_color_dialog_button_new(gtk_color_dialog_new());
        gtk_color_dialog_set_with_alpha(gtk_color_dialog_button_get_dialog(GTK_COLOR_DIALOG_BUTTON(b)), FALSE);
        const GdkRGBA k{ink_.r / 255.f, ink_.g / 255.f, ink_.b / 255.f, 1};
        gtk_color_dialog_button_set_rgba(GTK_COLOR_DIALOG_BUTTON(b), &k);
        onNotify(b, "notify::rgba", [this, b] {
            const GdkRGBA* q = gtk_color_dialog_button_get_rgba(GTK_COLOR_DIALOG_BUTTON(b));
            const auto u = [](float v) { return uint8_t(v * 255 + 0.5f); };
            ink_ = {u(q->red), u(q->green), u(q->blue)};
        });
        row(tr("Color"), b);
    }
    if (!area) dial(tr("Grosor (mm)"), t.width, 0.1, tool_ < 2 ? 5 : 30, 0.1, 1, [&t](double v) { t.width = v; });
    if (!erase) dial(tr("Opacidad"), t.opacity, 0.05, 1, 0.05, 2, [&t](double v) { t.opacity = v; });
    dial(tr("Suavizado"), smooth_, 0, 1, 0.05, 2, [this](double v) { smooth_ = v; });
    if (t.thin < 1 && !erase) {
        GtkWidget* c = gtk_switch_new();
        gtk_switch_set_active(GTK_SWITCH(c), taper_);
        onNotify(c, "notify::active", [this, c] { taper_ = gtk_switch_get_active(GTK_SWITCH(c)); });
        row(tr("Afinar puntas con ratón"), c);
    }
    heading(tr("Capas"));
    const auto& ls = p.sketch.layers;
    if (ls.empty()) note(tr("Se crea una capa con el primer trazo. La escena no se modifica."));
    else {
        layer_ = std::min(layer_, ls.size() - 1);
        std::vector<std::string> names;
        for (const comic::Layer& l : ls) names.push_back(l.name + (l.visible ? "" : tr(" (oculta)")));
        choice(tr("Capa"), names, int(layer_), [this](int i) { layer_ = size_t(i); rebuildProperties(); });
        check(tr("Visible"), ls[layer_].visible, [this](bool v) { panel()->sketch.layers[layer_].visible = v; });
        if (!p.blank()) check(tr("Ver también en el boceto"), ls[layer_].drafts, [this](bool v) { panel()->sketch.layers[layer_].drafts = v; });
        button(tr("Nueva capa encima"), [this] {
            edit("", [&] {
                auto& q = panel()->sketch.layers;
                int n = 1;
                const auto taken = [&] { for (const comic::Layer& l : q) if (l.name == tr("Capa ") + std::to_string(n)) return true; return false; };
                while (taken()) ++n;
                q.insert(q.begin() + long(layer_) + 1, {tr("Capa ") + std::to_string(n), true, panel()->draft.stage >= comic::Stage::Sketch, {}});
                ++layer_;
            });
            rebuildProperties();
        });
        button(tr("Eliminar esta capa"), [this] {
            edit("", [&] { auto& q = panel()->sketch.layers; q.erase(q.begin() + long(layer_)); if (q.empty()) panel()->sketch = {}; });
            reload();
            message(tr("Capa eliminada. Ctrl+Z la recupera"));
        });
    }
    button(tr("Terminar"), [this] { leaveSketch(); });
}
void Window::panelProperties() {
    const Panel& p = *panel();
    const Rect b = p.box();
    const int users = comic_.sceneUsers(p.scene);
    heading((tr("Panel ") + std::to_string(panel_ + 1) + " (mm)").c_str());
    const auto side = [&](const char* l, double v, double lo, double Rect::*m) {
        spin(l, v, lo, 3000, 1, 1, [this, m](double x) { Rect r = panel()->box(); r.*m = x; panel()->setBox(r); });
    };
    side("X", b.x, -100, &Rect::x); side("Y", b.y, -100, &Rect::y);
    side(tr("Ancho"), b.w, 5, &Rect::w); side(tr("Alto"), b.h, 5, &Rect::h);
    heading(tr("Borde"));
    check(tr("Visible"), p.border.visible, [this](bool v) { panel()->border.visible = v; });
    choice(tr("Línea"), {tr("Recta"), tr("Trazo natural"), tr("Esquinas curvas")}, int(p.border.line), [this](int i) { edit("", [&] { panel()->border.line = comic::LineType(i); }); refresh(false); });
    spin(tr("Grosor"), p.border.width, 0, 20, 0.1, 2, [this](double v) { panel()->border.width = v; });
    spin(tr("Radio de esquina"), p.border.corner, 0, 200, 1, 1, [this](double v) { panel()->border.corner = v; });
    spin(tr("Difuminado"), p.border.feather, 0, 200, 1, 1, [this](double v) { panel()->border.feather = v; });
    color(tr("Color"), p.border.color, [this](art::Color c) { panel()->border.color = c; });
    if (!p.blank()) {
        heading(tr("Fase del dibujo"));
        choice(tr("Fase"), {tr("Versión definitiva"), tr("Definitiva con guías"), tr("Boceto a lápiz"), tr("Solo construcción")}, int(p.draft.stage), [this](int i) { edit("", [&] { panel()->draft.stage = comic::Stage(i); }); rebuildProperties(); refresh(false); });
        if (p.draft.usesGuides()) {
            choice(tr("Método"), {tr("Loomis: bola y cruz"), tr("Reilly: curvas que enlazan"), tr("Bridgman: bloques")}, int(p.draft.method), [this](int i) { edit("", [&] { panel()->draft.method = art::Method(i); }); refresh(false); });
            color(tr("Color de las guías"), p.draft.color, [this](art::Color c) { panel()->draft.color = c; });
            spin(tr("Grosor (mm)"), p.draft.width, 0.05, 5, 0.05, 2, [this](double v) { panel()->draft.width = v; });
            button(tr("Crear versión definitiva"), [this] { edit("", [&] { panel()->draft.stage = comic::Stage::Final; }); rebuildProperties(); refresh(false); message(tr("Panel definitivo. En «Fase» puedes volver al boceto cuando quieras")); });
        }
        button(tr("Crear página con el proceso"), [this] { processPage(); });
    }
    heading(tr("Dibujo a mano"));
    if (review_.count(size_t(panel_))) {
        note(tr("⚠ La escena o la cámara han cambiado desde que hiciste el retoque. Compruébalo."));
        button(tr("Ya está revisado"), [this] { markReviewed(); });
    }
    button(p.sketch.empty() ? tr("Dibujar y retocar") : tr("Seguir dibujando"), [this] { enterSketch(); });
    heading(tr("Líneas de acción"));
    choice(tr("Tipo"), {tr("Ninguna"), tr("Hacia un punto"), tr("Paralelas")}, int(p.effect.type), [this](int i) { edit("", [&] { panel()->effect.type = comic::Effect::Type(i); }); rebuildProperties(); refresh(false); });
    if (p.effect.type != comic::Effect::Type::None) {
        const auto dial = [&](const char* l, double v, double lo, double hi, double step, int digits, double comic::Effect::*m) { slider(l, v, lo, hi, step, digits, [this, m](double x) { panel()->effect.*m = x; }); };
        if (p.effect.type == comic::Effect::Type::Focus) dial(tr("Punto: horizontal"), p.effect.x, 0, 1, 0.01, 2, &comic::Effect::x);
        else dial(tr("Ángulo (°)"), p.effect.angle, -180, 180, 1, 0, &comic::Effect::angle);
        dial(tr("Punto: vertical"), p.effect.y, 0, 1, 0.01, 2, &comic::Effect::y);
        dial(tr("Zona libre"), p.effect.clear, 0, 1.5, 0.05, 2, &comic::Effect::clear);
        dial(tr("Cantidad"), p.effect.density, 0, 1, 0.05, 2, &comic::Effect::density);
        dial(tr("Grosor (mm)"), p.effect.width, 0.1, 4, 0.1, 1, &comic::Effect::width);
        color(tr("Color"), p.effect.color, [this](art::Color c) { panel()->effect.color = c; });
    }
    heading(tr("Escena"));
    const auto pick = [&](const char* label, int how) {
        std::vector<std::string> v = sceneNames();
        v.insert(v.begin(), tr("Elegir…"));
        choice(label, v, 0, [this, how](int i) { if (i > 0) startScene(how, i - 1); });
    };
    if (p.blank()) {
        note(tr("Este panel está en blanco. Crea una escena nueva o elige una del cómic."));
        button(tr("Crear escena nueva"), [this] { startScene(0, 0); });
        if (!comic_.project.scenes.empty()) { pick(tr("Usar existente"), 1); pick(tr("Copiar existente"), 2); }
        return;
    }
    button(tr("Abrir escena"), [this] { enterScene(); });
    std::vector<std::string> keys{""}, names{tr("El del cómic")};
    int sel = 0;
    for (const auto& [k, s] : res_.styles) { if (k == p.style) sel = int(keys.size()); keys.push_back(k); names.push_back(s.name); }
    choice(tr("Estilo"), names, sel, [this, keys](int i) { edit("", [&] { panel()->style = keys[size_t(i)]; }); refresh(false); });
    choice(tr("Escena usada"), sceneNames(), int(p.scene), [this](int i) { startScene(1, i); });
    if (users > 1) {
        note(std::to_string(users) + tr(" paneles comparten esta escena: un cambio se ve en todos."));
        button(tr("Independizar con una copia"), [this] { edit("", [&] { comic_.detachScene(page_, size_t(panel_)); }); reload(); });
    }
    button(tr("Cambiar por una escena nueva"), [this] { startScene(0, 0); });
    button(tr("Dejar en blanco"), [this] { startScene(3, 0); });
}
void Window::refit() {
    comic::Text* t = text();
    if (!t) return;
    const double mid = t->box.y + t->box.h / 2;
    t->fit(*res_.fonts);
    if (t->autoHeight) t->box.y = mid - t->box.h / 2;  // crece desde el centro
}
void Window::textProperties() {
    using comic::Balloon;
    using comic::Text;
    const Text& t = *text();
    heading(tr("Texto"));
    GtkWidget* view = gtk_text_view_new();
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(view), GTK_WRAP_WORD_CHAR);
    gtk_text_view_set_accepts_tab(GTK_TEXT_VIEW(view), FALSE);
    gtk_text_view_set_left_margin(GTK_TEXT_VIEW(view), 6); gtk_text_view_set_right_margin(GTK_TEXT_VIEW(view), 6);
    gtk_text_view_set_top_margin(GTK_TEXT_VIEW(view), 6);
    GtkTextBuffer* buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(view));
    gtk_text_buffer_set_text(buf, t.text.c_str(), -1);
    // Al destruirse la vista también se vacía su contenido: solo se atiende si está viva.
    onChange(buf, "changed", [this, buf] {
        if (building_ || !text()) return;
        GtkTextIter a, b;
        gtk_text_buffer_get_bounds(buf, &a, &b);
        char* s = gtk_text_buffer_get_text(buf, &a, &b, FALSE);
        const std::string v = s;
        g_free(s);
        guarded([&] { edit("texto", [&] { text()->text = v; refit(); }); refresh(true); });
    });
    GtkWidget* sc = gtk_scrolled_window_new();
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(sc), view);
    gtk_scrolled_window_set_has_frame(GTK_SCROLLED_WINDOW(sc), TRUE);
    gtk_widget_set_size_request(sc, -1, 90);
    gtk_box_append(GTK_BOX(props_), sc);
    const auto set = [this](std::function<void(Text&)> f) { edit("", [&] { f(*text()); refit(); }); refresh(false); };
    choice(tr("Tipo"), {tr("Diálogo"), tr("Pensamiento"), tr("Grito"), tr("Susurro"), tr("Cartela"), tr("Sin globo")}, int(t.balloon), [this, set](int i) {
        set([i](Text& x) { x.balloon = Balloon(i); });
        rebuildProperties();
    });
    std::vector<std::string> names = res_.fonts->names();
    int sel = -1;
    for (size_t i = 0; i < names.size(); ++i) if (names[i] == t.font) sel = int(i);
    if (sel < 0) { names.push_back(t.font + tr(" (no instalada)")); sel = int(names.size()) - 1; }
    choice(tr("Fuente"), names, sel, [this, set, names](int i) { if (res_.fonts->has(names[size_t(i)])) set([&](Text& x) { x.font = names[size_t(i)]; }); });
    spin(tr("Tamaño (pt)"), t.size, 1, 2000, 1, 1, [this](double v) { text()->size = v; refit(); });
    spin(tr("Interlineado"), t.spacing, 0.3, 5, 0.05, 2, [this](double v) { text()->spacing = v; refit(); });
    choice(tr("Alineación"), {tr("Izquierda"), tr("Centro"), tr("Derecha")}, t.align, [set](int i) { set([i](Text& x) { x.align = i; }); });
    check(tr("Mayúsculas"), t.upper, [this](bool v) { text()->upper = v; refit(); });
    color(tr("Color"), t.color, [this](art::Color c) { text()->color = c; });
    check(tr("Color aunque el panel sea gris"), t.keepColor, [this](bool v) { text()->keepColor = v; });
    heading(t.balloon == Balloon::None ? tr("Contorno") : tr("Globo"));
    if (t.balloon != Balloon::None) color(tr("Fondo"), t.fill, [this](art::Color c) { text()->fill = c; });
    color(tr("Línea"), t.line, [this](art::Color c) { text()->line = c; });
    spin(tr("Grosor (mm)"), t.lineWidth, 0, 20, 0.1, 2, [this](double v) { text()->lineWidth = v; });
    if (t.balloon != Balloon::None && t.balloon != Balloon::Caption) check(tr("Cola"), t.hasTail, [this](bool v) { text()->hasTail = v; });
    heading(tr("Posición (mm)"));
    spin("X", t.box.x, -200, 3000, 1, 1, [this](double v) { text()->tail.x += v - text()->box.x; text()->box.x = v; });
    spin("Y", t.box.y, -200, 3000, 1, 1, [this](double v) { text()->tail.y += v - text()->box.y; text()->box.y = v; });
    spin(tr("Ancho"), t.box.w, 5, 3000, 1, 1, [this](double v) { text()->box.w = v; refit(); });
    check(tr("Alto automático"), t.autoHeight, [this](bool v) { text()->autoHeight = v; refit(); });
    spin(tr("Alto"), t.box.h, 3, 3000, 1, 1, [this](double v) { text()->autoHeight = false; text()->box.h = v; });
    spin(tr("Giro (°)"), t.angle, -360, 360, 5, 0, [this](double v) { text()->angle = v; });
    heading(tr("Más fuentes"));
    button(tr("Cargar las del sistema"), [this] {
        const int n = res_.fonts->addSystem();
        message(std::to_string(n) + tr(" fuentes añadidas. Comprueba su licencia antes de publicar."));
        rebuildProperties();
    });
    button(tr("Añadir archivo de fuente…"), [this] {
        chooseFile(false, tr("Añadir fuente (.ttf, .otf)"), "", [this](art::fs::path p) {
            const std::string e = art::pathToUtf8(p.extension());
            if (e != ".ttf" && e != ".otf" && e != ".TTF" && e != ".OTF") throw std::runtime_error(tr("elige un archivo .ttf u .otf"));
            art::fs::create_directories(userFonts());
            art::fs::copy_file(p, userFonts() / p.filename(), art::fs::copy_options::overwrite_existing);
            const int n = res_.fonts->addFolder(userFonts());
            message(n ? tr("Fuente añadida; estará disponible también en la próxima sesión") : tr("Esa fuente ya estaba o no se puede leer"));
            rebuildProperties();
        }, {"ttf", "otf"});
    });
}
void Window::addPicture() {
    // El destino se fija ahora: la selección puede cambiar con el diálogo abierto.
    leaveScene();
    const Rect page0{0, 0, comic_.format.width, comic_.format.height};
    const Rect box = panel() ? panel()->box() : page0;
    const Rect area{box.x + box.w * 0.2, box.y + box.h * 0.2, box.w * 0.6, box.h * 0.6};
    const size_t at = page_;
    chooseFile(false, tr("Insertar imagen o logo"), "", [this, area, at](art::fs::path p) {
        const std::string bytes = art::readFile(p, size_t(200) << 20);
        if (at >= comic_.pages.size()) return;
        edit("", [&] {
            const std::string name = comic_.addAsset(bytes);
            comic_.pages[at].pictures.push_back(comic_.placePicture(name, area));
        });
        page_ = at;
        selectPicture(int(page().pictures.size()) - 1);
        reload();
        message(tr("Imagen guardada dentro del cómic · arrástrala para moverla y usa las esquinas para el tamaño"));
    }, {"png", "jpg", "jpeg"});
}
void Window::pictureProperties() {
    const comic::Picture& q = *picture();
    heading(tr("Imagen"));
    const auto a = comic_.assets.find(q.asset);
    if (a != comic_.assets.end()) {
        const double ppi = comic_.resolution(q);
        note(std::to_string(a->second->image.width) + " × " + std::to_string(a->second->image.height) + tr(" píxeles · ") + std::to_string(int(ppi + 0.5)) + tr(" ppp a este tamaño") +
             (ppi < 299.5 ? tr(". Para imprenta conviene llegar a 300: redúcela o usa un archivo mayor.") : "."));
    }
    const auto side = [this](const char* l, double v, double lo, bool wide) {
        spin(l, v, lo, 3000, 1, 1, [this, wide](double x) {
            comic::Picture& t = *picture();
            double& mine = wide ? t.box.w : t.box.h;
            double& other = wide ? t.box.h : t.box.w;
            if (t.keepRatio) other *= x / mine;
            mine = x;
        });
    };
    spin(tr("X (mm)"), q.box.x, -1000, 3000, 1, 1, [this](double v) { picture()->box.x = v; });
    spin(tr("Y (mm)"), q.box.y, -1000, 3000, 1, 1, [this](double v) { picture()->box.y = v; });
    side(tr("Ancho (mm)"), q.box.w, 2, true);
    side(tr("Alto (mm)"), q.box.h, 2, false);
    check(tr("Mantener proporción"), q.keepRatio, [this](bool v) { picture()->keepRatio = v; });
    spin(tr("Giro (°)"), q.angle, -360, 360, 5, 0, [this](double v) { picture()->angle = v; });
    spin(tr("Opacidad (%)"), q.opacity * 100, 0, 100, 5, 0, [this](double v) { picture()->opacity = v / 100; });
    check(tr("Espejo horizontal"), q.flip, [this](bool v) { picture()->flip = v; });
    check(tr("Detrás de los paneles"), q.behind, [this](bool v) { picture()->behind = v; });
    const auto shift = [this](int d) {
        const int to = picture_ + d;
        if (to < 0 || to >= int(page().pictures.size())) return;
        edit("", [&] { std::swap(page().pictures[size_t(picture_)], page().pictures[size_t(to)]); });
        picture_ = to;
        refresh(false);
    };
    button(tr("Traer adelante"), [shift] { shift(1); });
    button(tr("Enviar atrás"), [shift] { shift(-1); });
    button(tr("Ajustar a toda la página"), [this] {
        edit("", [&] {
            comic::Picture& t = *picture();
            const Rect f = comic_.fullPage();
            const double k = std::max(f.w / t.box.w, f.h / t.box.h), w = t.box.w * k, h = t.box.h * k;  // cubre también el sangrado
            t.angle = 0;
            t.box = {f.x + (f.w - w) / 2, f.y + (f.h - h) / 2, w, h};
        });
        reload();
    });
    button(tr("Quitar imagen"), [this] { gtk_widget_activate_action(win_, "win.delete", nullptr); });
}
// Nombre de archivo a partir de un título; los acentos se conservan.
static std::string fileName(const std::string& title, const char* what) {
    std::string file;
    for (const char c : title) file += (static_cast<unsigned char>(c) < 0x80 && !g_ascii_isalnum(c)) ? '-' : c;
    if (file.find_first_not_of('-') == std::string::npos) throw std::runtime_error(std::string(tr("escribe un nombre para ")) + what);
    return "mi-" + file + ".json";
}
const std::vector<Window::Entry>& Window::catalog(const std::string& category) {
    const auto it = catalog_.find(category);
    if (it != catalog_.end()) return it->second;
    std::vector<Entry>& out = catalog_[category];
    for (const std::string& ref : lib_.list(category))
        try { const art::Json j = lib_.load(ref); out.push_back({ref, j.string("name", ref), j.string("group", ""), j.string("rig", "")}); }
        catch (const std::exception& e) { g_warning("%s", e.what()); }
    return out;
}
void Window::poseControls() {
    const art::Rig* r = rig(node_);
    if (!r) return;
    const art::Id root = scene().unitOf(node_);
    std::string kind;
    for (const auto& k : res_.rigs) if (&k.second == r) kind = k.first;
    heading(tr("Pose"));
    const auto menu = [&](const char* label, const char* category, std::function<void(const art::Json&)> apply, const std::string& only = "") {
        std::vector<std::string> refs{""}, titles{tr("Elegir…")};
        for (const Entry& e : catalog(category)) {
            if ((!e.rig.empty() && e.rig != kind) || (!only.empty() && e.group != only)) continue;
            titles.push_back(e.name);
            refs.push_back(e.ref);
        }
        if (refs.size() < 2) return;
        choice(label, titles, 0, [this, refs, apply](int i) {
            if (i <= 0) return;
            const art::Json j = lib_.load(refs[size_t(i)]);
            edit("", [&] { apply(j); });
            rebuildProperties();
            refresh(false);
        });
    };
    // Las poses van por grupos: son muchas para una sola lista.
    std::vector<std::string> groups{tr("Todas")};
    for (const Entry& e : catalog("poses"))
        if ((e.rig.empty() || e.rig == kind) && !e.group.empty() && std::find(groups.begin(), groups.end(), e.group) == groups.end()) groups.push_back(e.group);
    std::sort(groups.begin() + 1, groups.end());
    const auto now = std::find(groups.begin(), groups.end(), poseGroup_);
    const std::string group = now == groups.end() || now == groups.begin() ? "" : *now;
    if (groups.size() > 1)
        choice(tr("Tipo de pose"), groups, group.empty() ? 0 : int(now - groups.begin()), [this, groups](int i) {
            poseGroup_ = i > 0 ? groups[size_t(i)] : "";
            rebuildProperties();
        });
    menu(tr("Poner pose"), "poses", [this, root, r](const art::Json& j) { art::applyPose(scene(), root, *r, j); }, group);
    if (scene().find(root)->body)
        for (const auto& [label, side] : {std::pair{tr("Mano izquierda"), "izq"}, std::pair{tr("Mano derecha"), "der"}})
            menu(label, "hands", [this, root, r, side = std::string(side)](const art::Json& j) { art::applyHand(scene(), root, *r, j, side); });
    if (scene().find(root)->body || (scene().findByName("boca_izq", root) && scene().findByName("cabeza", root)))
        menu(tr("Expresión"), "expressions", [this, root, r](const art::Json& j) { art::applyExpression(scene(), root, *r, j); });
    if (scene().find(root)->creature) menu(tr("Gesto"), "gestures", [this, root, r](const art::Json& j) { art::applyGesture(scene(), root, *r, j); });
    button(tr("Reflejar izquierda y derecha"), [this, root, r] { edit("", [&] { art::mirrorPose(scene(), root, *r); }); rebuildProperties(); refresh(false); });
    GtkWidget* limit = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(limit), limits_);
    onNotify(limit, "notify::active", [this, limit] { limits_ = gtk_switch_get_active(GTK_SWITCH(limit)); });
    row(tr("Límites naturales"), limit);
    GtkWidget* name = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(name), tr("Nombre"));
    row(tr("Guardar pose"), name);
    button(tr("Guardar en mi biblioteca"), [this, name, root, r, kind] {
        const std::string title = gtk_editable_get_text(GTK_EDITABLE(name));
        const std::string file = fileName(title, tr("la pose"));
        const art::fs::path dir = userLibrary() / "poses";
        art::fs::create_directories(dir);
        art::writeFile(dir / art::pathFromUtf8(file), art::poseToJson(scene(), root, *r, title, kind).dump());
        libraryChanged("poses");
        message(tr("Pose guardada: aparece en la lista para cualquier personaje del mismo tipo"));
        rebuildProperties();
    });
}
void Window::changeBody(const std::function<void(art::Body&)>& f) {
    const art::Node* n = node_ ? look().find(scene().unitOf(node_)) : nullptr;
    if (!n || !n->body) return;
    art::Body b = *n->body;
    const std::string who = n->person;
    const art::Id root = n->id;
    f(b);
    if (who.empty()) art::setBody(scene(), root, b);
    else comic_.changePerson(who, b);
}
// Los accesorios de un solo lado (parche, garfio) lo indican en sus piezas.
static std::string sideOf(const art::Json& w) {
    for (const char* list : {"parts", "add"})
        if (!w[list].isNull()) for (const art::Json& p : w[list].items()) if (!p["side"].isNull()) return p["side"].string();
    return {};
}
static art::Json withSide(art::Json w, const std::string& side) {
    const std::string old = sideOf(w);
    const auto swap = [&](std::string n) {
        if (n.size() > 4 && n.compare(n.size() - 4, 4, "_" + old) == 0) n.replace(n.size() - 3, 3, side);
        return n;
    };
    for (const char* list : {"parts", "add"}) {
        if (w[list].isNull()) continue;
        art::Json all = art::Json::array();
        for (art::Json p : w[list].items()) { if (!p["side"].isNull()) p.replace("side", side); all.push(std::move(p)); }
        w.replace(list, std::move(all));
    }
    if (!w["cover"].isNull()) {
        art::Json all = art::Json::array();
        for (const art::Json& c : w["cover"].items()) {
            art::Json k = art::Json::array();
            k.push(swap(c.items()[0].string()));
            for (size_t i = 1; i < c.items().size(); ++i) k.push(c.items()[i]);
            all.push(std::move(k));
        }
        w.replace("cover", std::move(all));
    }
    return w;
}
static constexpr const char *kHair = comic::Wardrobe::kHair, *kBeard = comic::Wardrobe::kBeard;
const comic::Wardrobe& Window::wardrobe() {
    if (!wardrobe_) wardrobe_ = std::make_unique<comic::Wardrobe>(lib_);
    return *wardrobe_;
}
// Conjuntos, y cada prenda por separado: color, puesta o no, y quitarla del todo.
void Window::clothesControls(const art::Body& b) {
    section(tr("Ropa y accesorios"), [&] {
        const comic::Wardrobe& closet = wardrobe();
        std::vector<std::pair<std::string, std::string>> sets;                  // título, archivo
        for (const Entry& e : catalog("outfits")) sets.push_back({tr(e.group.empty() ? std::string("Míos") : e.group) + " · " + tr(e.name), e.ref});
        std::sort(sets.begin(), sets.end(), [](const auto& x, const auto& y) { return g_utf8_collate(x.first.c_str(), y.first.c_str()) < 0; });
        std::vector<std::string> titles{tr("Elegir…")};
        for (const auto& k : sets) titles.push_back(k.first);
        choice(tr("Poner conjunto"), titles, 0, [this, sets](int i) {
            if (i <= 0) return;
            const art::Json j = lib_.load(sets[size_t(i) - 1].second);
            std::vector<art::Json> pieces;
            for (const art::Json& w : j["wear"].items()) pieces.push_back(lib_.resolveWear(w));
            edit("", [&] { changeBody([&](art::Body& q) { wardrobe().dress(q, pieces); }); });
            rebuildProperties(); refresh(false);
            message(tr("Conjunto puesto. Cada pieza se puede apagar, quitar o cambiar por separado"));
        });
        bool any = false;
        for (size_t i = 0; i < b.wear.size(); ++i) {
            const art::Json& w = b.wear[i];
            if (comic::Wardrobe::isHair(closet.of(w))) continue;                // en su propio apartado
            if (!any) note(tr("Prendas, de dentro afuera. El interruptor la quita sin perderla."));
            any = true;
            GtkWidget* box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
            const std::string title = tr(w.string("name", "Prenda"));
            const art::Json& c = w["color"];
            if (!c.isNull() && c.string()[0] == '#')
                gtk_box_append(GTK_BOX(box), colorButton(art::colorFromJson(c, {}), [this, i](art::Color k) { changeBody([&](art::Body& q) { if (i < q.wear.size()) q.wear[i].replace("color", art::colorToJson(k)); }); }));
            GtkWidget* on = gtk_switch_new();
            gtk_widget_set_valign(on, GTK_ALIGN_CENTER);
            gtk_widget_set_tooltip_text(on, tr("Puesta o quitada"));
            gtk_switch_set_active(GTK_SWITCH(on), !w.boolean("off", false));
            onNotify(on, "notify::active", [this, on, i] {
                guarded([&] { edit("", [&] { changeBody([&](art::Body& q) { if (i < q.wear.size()) q.wear[i].replace("off", !gtk_switch_get_active(GTK_SWITCH(on))); }); }); refresh(false); });
            });
            gtk_box_append(GTK_BOX(box), on);
            GtkWidget* out = gtk_button_new_with_label("×");
            gtk_widget_set_tooltip_text(out, tr("Quitar de la lista"));
            onChange(out, "clicked", [this, i] {
                guarded([&] { edit("", [&] { changeBody([&](art::Body& q) { if (i < q.wear.size()) q.wear.erase(q.wear.begin() + long(i)); }); }); rebuildProperties(); refresh(false); });
            });
            gtk_box_append(GTK_BOX(box), out);
            GtkWidget* label = gtk_widget_get_first_child(row(title.c_str(), box));
            gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_END);
            gtk_label_set_width_chars(GTK_LABEL(label), 16);
            gtk_widget_set_tooltip_text(label, title.c_str());
            if (const std::string side = sideOf(w); !side.empty())
                choice(tr("Lado"), {tr("Izquierdo"), tr("Derecho")}, side == "der", [this, i](int k) { edit("", [&] { changeBody([&](art::Body& q) { if (i < q.wear.size()) q.wear[i] = withSide(q.wear[i], k ? "der" : "izq"); }); }); refresh(false); });
        }
        std::vector<std::string> groups = closet.groups();
        groups.insert(groups.begin(), tr("Todas"));
        const auto now = std::find(groups.begin(), groups.end(), clothesGroup_);
        const std::string only = now == groups.end() || now == groups.begin() ? "" : *now;
        choice(tr("Tipo de prenda"), groups, only.empty() ? 0 : int(now - groups.begin()), [this, groups](int i) { clothesGroup_ = i > 0 ? groups[size_t(i)] : ""; rebuildProperties(); });
        std::vector<std::pair<std::string, std::string>> items;
        for (const comic::Garment& g : closet.all()) if (!comic::Wardrobe::isHair(g) && (only.empty() || g.group == only)) items.push_back({tr(g.name), g.ref});
        std::sort(items.begin(), items.end(), [](const auto& x, const auto& y) { return g_utf8_collate(x.first.c_str(), y.first.c_str()) < 0; });
        std::vector<std::string> names{tr("Elegir…")};
        for (const auto& k : items) names.push_back(k.first);
        choice(tr("Añadir prenda"), names, 0, [this, items](int i) {
            if (i <= 0) return;
            const art::Json w = lib_.load(items[size_t(i) - 1].second);
            std::string gone;
            edit("", [&] { changeBody([&](art::Body& q) { gone = wardrobe().put(q, w); }); });
            rebuildProperties(); refresh(false);
            if (!gone.empty()) message(items[size_t(i) - 1].first + tr(" sustituye a ") + tr(gone));
        });
        GtkWidget* name = gtk_entry_new();
        gtk_entry_set_placeholder_text(GTK_ENTRY(name), tr("Nombre"));
        row(tr("Guardar conjunto"), name);
        button(tr("Guardar conjunto en mi biblioteca"), [this, name] {
            const std::string title = gtk_editable_get_text(GTK_EDITABLE(name));
            const std::string file = fileName(title, tr("el conjunto"));
            const art::Node* n = look().find(scene().unitOf(node_));
            if (!n || !n->body) return;
            const art::fs::path dir = userLibrary() / "outfits";
            art::fs::create_directories(dir);
            art::writeFile(dir / art::pathFromUtf8(file), wardrobe().outfit(*n->body, title).dump());
        libraryChanged("outfits");
            message(tr("Conjunto guardado: aparece en «Poner conjunto», en Míos"));
            rebuildProperties();
        });
    });
}
// Tipo de cuerpo: mueve los deslizadores de "Cuerpo"; después se siguen ajustando.
void Window::typeControl(const art::Body& b) {
    struct Kind { std::string name; std::map<std::string, double> params; };
    std::vector<Kind> all;
    if (types_.empty())
        for (const std::string& ref : lib_.list("bodies"))
            try {
                const art::Json j = lib_.load(ref);
                std::map<std::string, double> m;
                for (const auto& [key, v] : j["params"].members()) m[key] = v.number();
                types_.push_back({j.string("name", ref), std::move(m)});
            } catch (const std::exception& e) { g_warning("%s", e.what()); }
    for (const auto& [name, m] : types_) all.push_back({name, m});
    if (all.empty()) return;
    const auto personal = [](const std::string& k) { return k == "altura" || k == "edad" || k == "sexo"; };
    int now = 0;
    for (size_t i = 0; i < all.size(); ++i) {
        bool same = true;
        for (const auto& p : b.params) same &= p.first.rfind("cm_", 0) != 0 || all[i].params.count(p.first) == 1;   // medida puesta a mano
        for (const auto& [k, v] : all[i].params) if (!personal(k)) { const auto q = b.params.find(k); same &= q == b.params.end() ? k.rfind("cm_", 0) != 0 && std::fabs(b.get(k) - v) < 1e-6 : std::fabs(q->second - v) < 1e-6; }
        for (const art::BodyParam& p : art::bodyParams()) {
            if (std::string(p.group) != "Cuerpo") continue;
            const auto v = all[i].params.find(p.key);
            if (v == all[i].params.end() && personal(p.key)) continue;
            same &= std::fabs(b.get(p.key) - (v == all[i].params.end() ? p.def : v->second)) < 1e-6;
        }
        if (same) now = int(i) + 1;                       // el más concreto va después
    }
    std::vector<std::string> titles{tr("A medida")};
    for (const Kind& k : all) titles.push_back(k.name);
    choice(tr("Tipo de cuerpo"), titles, now, [this, all, now, personal](int i) {
        if (i <= 0 || size_t(i) > all.size()) return;
        edit("", [&] {
            changeBody([&](art::Body& q) {
                const auto& to = all[size_t(i) - 1].params;
                // La altura y la edad son de cada personaje, salvo que las pusiera el tipo anterior.
                if (now) for (const auto& [k, v] : all[size_t(now) - 1].params) if (k != "sexo") q.params.erase(k);
                for (const art::BodyParam& p : art::bodyParams()) if (std::string(p.group) == "Cuerpo" && !personal(p.key)) q.params.erase(p.key);
                for (auto k = q.params.begin(); k != q.params.end();) k = k->first.rfind("cm_", 0) == 0 ? q.params.erase(k) : std::next(k);
                for (const auto& [k, v] : to) q.params[k] = v;
            });
        });
        rebuildProperties(); refresh(false);
    });
    note(tr("Mueve los controles de «Cuerpo», que puedes seguir ajustando."));
}
// Peinados y barbas: uno de cada, y elegir otro sustituye al que hubiera.
void Window::hairControls(const art::Body& b) {
    const comic::Wardrobe& closet = wardrobe();
    section(tr("Pelo y barba"), [&] {
        for (const auto& [label, none, group] : {std::tuple{tr("Peinado"), tr("Sin pelo"), kHair}, std::tuple{tr("Barba o bigote"), tr("Sin barba"), kBeard}}) {
            std::vector<std::pair<std::string, std::string>> all;               // nombre, archivo
            for (const comic::Garment& g : closet.all()) if (g.group == group) all.push_back({tr(g.name), g.ref});
            std::sort(all.begin(), all.end(), [](const auto& x, const auto& y) { return g_utf8_collate(x.first.c_str(), y.first.c_str()) < 0; });
            std::vector<std::string> titles{none};
            for (const auto& a : all) titles.push_back(a.first);
            int now = 0;
            for (const art::Json& w : b.wear)
                if (closet.of(w).group == group) {
                    const std::string n = tr(w.string("name", ""));
                    for (size_t i = 0; i < all.size(); ++i) if (all[i].first == n) now = int(i) + 1;
                    if (!now) { titles.push_back(n); now = int(titles.size()) - 1; }    // uno propio del cómic
                }
            choice(label, titles, now, [this, all, group = std::string(group)](int i) {
                if (i < 0 || size_t(i) > all.size()) return;
                const art::Json j = i ? lib_.load(all[size_t(i) - 1].second) : art::Json();
                edit("", [&] {
                    changeBody([&](art::Body& q) {
                        size_t at = q.wear.size();
                        art::Json tone;
                        for (size_t k = q.wear.size(); k-- > 0;)
                            if (wardrobe().of(q.wear[k]).group == group) { at = k; tone = q.wear[k]["color"]; q.wear.erase(q.wear.begin() + long(k)); }
                        if (j.isNull()) return;
                        art::Json w = j;
                        if (!tone.isNull()) w.replace("color", tone);        // conserva un color puesto a mano
                        if (at >= q.wear.size() && group == kHair) at = 0;     // el pelo, debajo de sombreros y gafas
                        q.wear.insert(q.wear.begin() + long(std::min(at, q.wear.size())), std::move(w));
                    });
                });
                rebuildProperties(); refresh(false);
            });
        }
        color(tr("Color del pelo"), b.color("pelo"), [this](art::Color c) { changeBody([&](art::Body& q) { q.colors["pelo"] = c; }); });
        note(tr("La barba de pocos días es el control «Barba corta», en Cara."));
    });
}
void Window::libraryChoice(const char* label, const char* category, std::function<void(const art::Json&)> add) {
    std::vector<std::string> refs{""}, titles{tr("Elegir…")};
    for (const Entry& e : catalog(category)) { titles.push_back(e.name); refs.push_back(e.ref); }
    choice(label, titles, 0, [this, refs, add = std::move(add)](int i) {
        if (i <= 0) return;
        const art::Json j = lib_.load(refs[size_t(i)]);
        edit("", [&] { add(j); });
        rebuildProperties(); refresh(false);
    });
}
void Window::markControls(const art::Body& b) {
    section(tr("Tatuajes y cicatrices"), [&] {
        note(tr("Van sobre la piel: la ropa los tapa."));
        const auto change = [this](size_t i, const std::string& key, art::Json v) {
            changeBody([&](art::Body& q) { if (i < q.marks.size()) q.marks[i].replace(key, std::move(v)); });
        };
        for (size_t i = 0; i < b.marks.size(); ++i) {
            const art::Json& m = b.marks[i];
            section(std::to_string(i + 1) + ". " + tr(m.string("name", "Marca")), [&] {
                std::vector<std::string> places;
                int sel = -1;
                for (const art::BodyPlace& p : art::markPlaces()) { if (m.string("bone", "torso") == p.bone) sel = int(places.size()); places.push_back(p.label); }
                choice(tr("Lugar"), places, sel, [this, i, change](int k) { edit("", [&] { change(i, "bone", art::markPlaces()[size_t(k)].bone); }); refresh(false); });
                const auto dial = [&](const char* label, const char* key, double def, double lo, double hi, double step, int digits) {
                    slider(label, m.number(key, def), lo, hi, step, digits, [i, key = std::string(key), change](double v) { change(i, key, v); });
                };
                dial(tr("Altura"), "along", 0.5, 0, 1, 0.01, 2);
                dial(tr("Alrededor (°)"), "around", 0, -180, 180, 2, 0);
                dial(tr("Tamaño (cm)"), "size", 8, 1, 60, 0.5, 1);
                dial(tr("Giro (°)"), "turn", 0, -180, 180, 2, 0);
                dial(tr("Intensidad"), "opacity", 0.85, 0.05, 1, 0.05, 2);
                if (!m["paths"].isNull()) color(tr("Color"), art::colorFromJson(m["color"], {32, 40, 58}), [i, change](art::Color c) { change(i, "color", art::colorToJson(c)); });
                check(tr("Rodear como un brazalete"), m.boolean("wrap", false), [i, change](bool v) { change(i, "wrap", v); });
                check(tr("Reflejar"), m.boolean("flip", false), [i, change](bool v) { change(i, "flip", v); });
                button(tr("Quitar"), [this, i] {
                    edit("", [&] { changeBody([&](art::Body& q) { if (i < q.marks.size()) q.marks.erase(q.marks.begin() + long(i)); }); });
                    rebuildProperties(); refresh(false);
                });
            });
        }
        libraryChoice(tr("Añadir dibujo"), "marks", [this](const art::Json& j) {
            art::Json m = j;
            if (m["bone"].isNull()) m.set("bone", "antebrazo_izq");
            changeBody([&](art::Body& q) { q.marks.push_back(m); open_.insert(std::to_string(q.marks.size()) + ". " + tr(m.string("name", "Marca"))); });
        });
        button(tr("Añadir una imagen mía…"), [this] {
            const art::Id who = node_;
            chooseFile(false, tr("Imagen para el tatuaje"), "", [this, who](art::fs::path p) {
                if (!inScene_ || !panel() || !scene().find(who)) return;
                node_ = who;
                auto a = std::make_shared<art::Asset>();
                a->bytes = art::readFile(p, size_t(50) << 20);
                a->image = art::decodeImage(a->bytes);
                const std::string file = art::assetName(a->bytes), title = art::pathToUtf8(p.stem());
                edit("", [&] {
                    changeBody([&](art::Body& q) {
                        art::Json m = art::Json::object();
                        m.set("name", title); m.set("image", file); m.set("bone", "antebrazo_izq"); m.set("size", 8.0); m.set("opacity", 0.9);
                        q.images[file] = a;
                        q.marks.push_back(std::move(m));
                        open_.insert(std::to_string(q.marks.size()) + ". " + title);
                    });
                });
                rebuildProperties(); refresh(false);
                message(a->image.alpha ? tr("Tatuaje guardado dentro del cómic") : tr("Tatuaje guardado dentro del cómic · la imagen no tiene fondo transparente: se verá su rectángulo"));
            }, {"png", "jpg", "jpeg"});
        });
    });
}
// Colores y dibujo del pelaje de un animal.
void Window::creatureControls() {
    const art::Node* n = look().find(scene().unitOf(node_));
    if (!n || !n->creature) return;
    const art::Creature c = *n->creature;
    const auto change = [this](const std::function<void(art::Creature&)>& f) {
        const art::Id root = scene().unitOf(node_);
        const art::Node* q = look().find(root);
        if (!q || !q->creature) return;
        art::Creature next = *q->creature;
        f(next);
        art::setCreature(scene(), root, next);
    };
    slider(tr("Tamaño de la cabeza"), c.head, 0.7, 2, 0.05, 2, [change](double v) { change([&](art::Creature& q) { q.head = v; }); });
    heading(tr("Pelaje"));
    choice(tr("Dibujo"), {art::coatNames().begin(), art::coatNames().end()}, c.coat, [this, change](int i) { edit("", [&] { change([&](art::Creature& q) { q.coat = i; }); }); rebuildProperties(); refresh(false); });
    if (c.coat) {
        slider(tr("Cantidad"), c.coatAmount, 0, 1, 0.05, 2, [change](double v) { change([&](art::Creature& q) { q.coatAmount = v; }); });
        slider(tr("Tamaño"), c.coatSize, 0.3, 3, 0.05, 2, [change](double v) { change([&](art::Creature& q) { q.coatSize = v; }); });
    }
    slider(tr("Textura del pelo"), c.fur, 0, 1, 0.05, 2, [change](double v) { change([&](art::Creature& q) { q.fur = v; }); });
    for (const auto& [key, v] : c.colors) color(art::coatPart(key).c_str(), v, [change, key = key](art::Color k) { change([&](art::Creature& q) { q.colors[key] = k; }); });
    GtkWidget* name = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(name), tr("Nombre"));
    row(tr("Guardar animal"), name);
    button(tr("Guardar animal en mi biblioteca"), [this, name] {
        const std::string title = gtk_editable_get_text(GTK_EDITABLE(name));
        const std::string file = fileName(title, tr("el animal"));
        const art::Id root = scene().unitOf(node_);
        const art::Node* q = look().find(root);
        if (!q || !q->creature) return;
        const art::Json o = art::creatureAsset(scene(), root, title);
        art::fs::create_directories(userLibrary() / "characters");
        art::writeFile(userLibrary() / "characters" / art::pathFromUtf8(file), o.dump());
        libraryChanged("characters");
        message(tr("Animal guardado: está en la biblioteca, en «Guardados por mí»"));
        rebuildProperties();
    });
}
void Window::buildingControls() {
    const art::Node* n = look().find(scene().unitOf(node_));
    if (!n || !n->building) return;
    const art::Building b = *n->building;
    if (const art::Id o = art::openingOf(scene(), node_)) {
        const std::string name = scene().find(o)->name;
        heading(tr("Puerta o ventana"));
        note(trName(name));
        slider(tr("Abierta"), art::openness(scene(), o), 0, 1, 0.05, 2, [this, name](double v) { changeBuilding([&](art::Building& q) { q.open[name] = v; }); });
        if (b.open.count(name)) button(tr("Volver a lo general del edificio"), [this, name] { edit("", [&] { changeBuilding([&](art::Building& q) { q.open.erase(name); }); }); rebuildProperties(); refresh(false); });
    }
    {
        const auto& kinds = art::buildingKinds();
        const auto it = std::find_if(kinds.begin(), kinds.end(), [&](const art::BuildingKind& k) { return b.kind == k.key; });
        heading(it == kinds.end() ? "Edificio" : it->label);
        if (!b.kind.empty() && b.kind != "habitacion" && b.kind != "terreno") button(tr("Otra variación"), [this] {
            edit("", [&] { changeBuilding([&](art::Building& q) { q.params["variacion"] = std::fmod(q.get("variacion") + 1, 1000); }); });
            rebuildProperties(); refresh(false);
        });
    }
    if (b.kind == "terreno") {
        note(tr("Plano, hasta el horizonte: zonas, calles y caminos que se dibujan desde arriba"));
        button(tr("Editar terreno…"), [this] { guarded([&] { openTerrain(); }); });
    }
    const auto& params = art::buildingParams(b.kind.c_str());
    std::vector<std::string> groups;
    for (const art::BuildingParam& p : params) if (std::find(groups.begin(), groups.end(), p.group) == groups.end()) groups.push_back(p.group);
    const std::string kind = b.kind;
    for (const std::string& g : groups)
        section(g, [&] {
            if (g == "Rótulo y emblema") {
                GtkWidget* e = gtk_entry_new();
                gtk_editable_set_text(GTK_EDITABLE(e), b.sign.c_str());
                gtk_entry_set_max_length(GTK_ENTRY(e), 60);
                onChange(e, "changed", [this, e] {
                    if (building_) return;
                    guarded([&] { edit("rótulo", [&] { changeBuilding([&](art::Building& q) { q.sign = gtk_editable_get_text(GTK_EDITABLE(e)); }); }); refresh(true); });
                });
                row(tr("Texto"), e);
            }
            for (const art::BuildingParam& p : art::buildingParams(kind.c_str())) {
                if (g != p.group) continue;
                const auto put = [this, key = std::string(p.key)](double v) { changeBuilding([&](art::Building& q) { q.params[key] = v; }); };
                if (!p.options.empty()) choice(p.label, {p.options.begin(), p.options.end()}, int(b.get(p.key) + 0.5), [this, put](int i) { edit("", [&] { put(i); }); refresh(false); });
                else if (p.digits == 0) spin(p.label, b.get(p.key), p.lo, p.hi, p.step, 0, put);
                else slider(p.label, b.get(p.key), p.lo, p.hi, p.step, p.digits, put);
            }
        });
    if (b.kind != "terreno") section(tr("Colores y materiales"), [&] {
        for (const art::BuildingPart& p : art::buildingParts(kind.c_str())) {
            color(p.label, b.color(p.key), [this, key = std::string(p.key)](art::Color c) { changeBuilding([&](art::Building& q) { q.colors[key] = c; }); });
            const std::string k = p.key;
            const bool room = kind == "habitacion";
            if (!kind.empty() && !room) continue;
            if (!room && k != "muro" && k != "planta_baja" && k != "tejado" && k != "zocalo" && k != "puerta") continue;
            if (room && (k == "marco" || k == "hierro" || k == "cortina")) continue;
            static const std::vector<const char*> indoors{"", "parquet", "madera", "baldosa", "damero", "azulejo", "papel", "lunares", "yeso", "ladrillo", "piedra", "adoquin"}, outdoors{"", "yeso", "ladrillo", "piedra", "madera", "teja", "paja", "chapa", "adoquin", "rayas"};
            std::vector<std::string> looks, keys;
            int now = 0;
            for (const char* q : room ? indoors : outdoors)
                for (const auto& [key, label] : art::patternNames()) if (std::string(key) == q) { if (b.pattern(k) == q) now = int(looks.size()); looks.push_back(label); keys.push_back(q); }
            choice(tr("Material"), looks, now, [this, k, keys](int i) { edit("", [&] { changeBuilding([&](art::Building& q) { q.patterns[k] = keys[size_t(i)]; }); }); refresh(false); });
        }
    });
    GtkWidget* name = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(name), tr("Nombre"));
    const bool isRoom = kind == "habitacion";
    row(kind.empty() ? tr("Guardar edificio") : isRoom ? tr("Guardar habitación") : kind == "terreno" ? tr("Guardar terreno") : tr("Guardar elemento"), name);
    const auto keep = [this, name](bool furnished) {
        const std::string title = gtk_editable_get_text(GTK_EDITABLE(name));
        const std::string file = fileName(title, tr("el elemento"));
        const art::Node* q = look().find(scene().unitOf(node_));
        if (!q || !q->building) return;
        const std::string group = q->building->kind.empty() ? "Mis edificios" : q->building->kind == "habitacion" ? "Mis habitaciones" : q->building->kind == "terreno" ? "Mis terrenos" : "Mis elementos";
        size_t many = 0;
        art::Json o = art::Json::object();
        if (furnished) { many = art::furnitureOf(look(), q->id).size(); o = art::furnishedToJson(look(), q->id, title, group); }
        else { o.set("name", title); o.set("kind", "object"); o.set("group", group); o.set("building", q->building->toJson()); }
        art::fs::create_directories(userLibrary() / "objects");
        art::writeFile(userLibrary() / "objects" / art::pathFromUtf8(file), o.dump());
        libraryChanged("objects");
        message((furnished ? tr("Guardado con ") + std::to_string(many) + (many == 1 ? tr(" mueble") : tr(" muebles")) : std::string(tr("Guardado"))) + tr(": está en la biblioteca, en Estructuras u Objetos"));
        rebuildProperties();
    };
    if (isRoom) button(tr("Guardar con sus muebles"), [keep] { keep(true); });
    button(kind.empty() ? tr("Guardar edificio en mi biblioteca") : isRoom ? tr("Guardar vacía") : tr("Guardar en mi biblioteca"), [keep] { keep(false); });
}
void Window::bodyControls() {
    const art::Node* n = node_ ? look().find(scene().unitOf(node_)) : nullptr;
    if (!n || !n->body) return;
    const art::Body b = *n->body;
    const std::string who = n->person;
    heading(tr("Personaje"));
    int scenes = 1;
    for (const auto& p : comic_.people()) if (p.key == who) scenes = p.scenes;
    if (scenes > 1) note(tr("Sale en ") + std::to_string(scenes) + tr(" escenas: los cambios se ven en todas."));
    if (!shelf_) button(tr("Separar una copia para esta escena"), [this] {
        edit("", [&] { comic_.splitPerson(panel()->scene, scene().unitOf(node_)); });
        rebuildProperties();
        message(tr("Ahora es otro personaje: sus cambios ya no afectan al original"));
    });
    typeControl(b);
    std::vector<std::string> groups;
    for (const art::BodyParam& p : art::bodyParams()) if (std::find(groups.begin(), groups.end(), p.group) == groups.end()) groups.push_back(p.group);
    for (const std::string& g : groups)
        section(g, [&] {
            for (const art::BodyParam& p : art::bodyParams())
                if (g != p.group) continue;
                else if (!p.options.empty()) choice(p.label, {p.options.begin(), p.options.end()}, int(b.get(p.key) + 0.5), [this, key = std::string(p.key)](int i) { edit("", [&] { changeBody([&](art::Body& q) { q.params[key] = i; }); }); refresh(false); });
                else slider(p.label, b.get(p.key), p.lo, p.hi, p.step, p.digits, [this, key = std::string(p.key)](double v) { changeBody([&](art::Body& q) { q.params[key] = v; }); });
        });
    section(tr("Medidas exactas (cm)"), [&] {
        note(tr("Se calculan solas. Al escribir una, queda fija."));
        for (const art::BodyMeasure& m : art::bodyMeasures())
            spin(m.label, b.measure(m.key), m.lo, m.hi, 0.5, 1, [this, key = "cm_" + std::string(m.key)](double v) { changeBody([&](art::Body& q) { q.params[key] = v; }); });
        button(tr("Volver a las medidas automáticas"), [this] {
            edit("", [&] { changeBody([](art::Body& q) { for (auto i = q.params.begin(); i != q.params.end();) i = i->first.rfind("cm_", 0) == 0 ? q.params.erase(i) : std::next(i); }); });
            rebuildProperties(); refresh(false);
        });
    });
    section(tr("Colores"), [&] {
        for (const auto& [label, key] : {std::pair{tr("Piel"), "piel"}, std::pair{tr("Pelo"), "pelo"}, std::pair{tr("Ojos"), "ojos"}, std::pair{tr("Labios"), "labios"}})
            color(label, b.color(key), [this, key = std::string(key)](art::Color c) { changeBody([&](art::Body& q) { q.colors[key] = c; }); });
    });
    hairControls(b);
    clothesControls(b);
    markControls(b);
    section(tr("Asimetrías"), [&] {
        for (const auto& [label, key] : {std::pair{tr("Ojo izquierdo"), "ojo_izq"}, std::pair{tr("Ojo derecho"), "ojo_der"}})
            choice(label, {tr("Normal"), tr("Siempre cerrado"), tr("Le falta"), tr("Ciego")}, int(b.get(key) + 0.5), [this, key = std::string(key)](int i) { edit("", [&] { changeBody([&](art::Body& q) { q.params[key] = i; }); }); refresh(false); });
        note(tr("Partes que le faltan:"));
        for (const art::BodyPlace& p : art::missingPlaces()) {
            const bool gone = std::find(b.missing.begin(), b.missing.end(), p.bone) != b.missing.end();
            check(p.label, gone, [this, bone = std::string(p.bone)](bool v) {
                changeBody([&](art::Body& q) {
                    q.missing.erase(std::remove(q.missing.begin(), q.missing.end(), bone), q.missing.end());
                    if (v) q.missing.push_back(bone);
                });
            });
        }
    });
    section(tr("Cara a medida"), [&] {
        const art::Face f = n->face ? *n->face : art::Face{};
        struct Dial { const char* label; double art::Face::*m; double lo, hi; };
        for (const Dial& d : {Dial{tr("Ojo izquierdo"), &art::Face::eyeL, 0, 1.5}, Dial{tr("Ojo derecho"), &art::Face::eyeR, 0, 1.5}, Dial{tr("Cejas: altura"), &art::Face::browLift, -1.5, 2}, Dial{tr("Cejas: enfado"), &art::Face::browTilt, -1.5, 1.5},
                              Dial{tr("Sonrisa"), &art::Face::mouthCurve, -1.5, 1.5}, Dial{tr("Boca abierta"), &art::Face::mouthOpen, 0, 1}, Dial{tr("Ancho de la boca"), &art::Face::mouthWidth, 0.3, 1.6}, Dial{tr("Dientes"), &art::Face::teeth, 0, 1},
                              Dial{tr("Boca torcida"), &art::Face::mouthSkew, -1, 1}, Dial{tr("Boca temblorosa"), &art::Face::mouthWave, 0, 1}, Dial{tr("Lengua fuera"), &art::Face::tongue, 0, 1}, Dial{tr("Colmillos"), &art::Face::fangs, 0, 1},
                              Dial{tr("Ojos sonrientes"), &art::Face::smile, 0, 1}, Dial{tr("Pupila"), &art::Face::pupil, 0.3, 1.8}, Dial{tr("Ceja derecha: altura"), &art::Face::browLiftR, -2, 2},
                              Dial{tr("Rubor"), &art::Face::blush, 0, 1}, Dial{tr("Sudor"), &art::Face::sweat, 0, 1}, Dial{tr("Lágrimas"), &art::Face::tears, 0, 2}, Dial{tr("Mirada: lado"), &art::Face::gazeX, -1, 1}, Dial{tr("Mirada: altura"), &art::Face::gazeY, -1, 1}})
            slider(d.label, f.*d.m, d.lo, d.hi, 0.05, 2, [this, m = d.m](double v) {
                art::Node* r = scene().find(scene().unitOf(node_));
                if (!r) return;
                art::Face g = r->face ? *r->face : art::Face{};
                g.*m = v;
                r->face = std::make_shared<const art::Face>(g);
            });
        const auto put = [this](double art::Face::*m, double v) {
            edit("", [&] {
                if (art::Node* r = scene().find(scene().unitOf(node_))) { art::Face g = r->face ? *r->face : art::Face{}; g.*m = v; r->face = std::make_shared<const art::Face>(g); }
            });
            refresh(false);
        };
        choice(tr("Ojos de historieta"), {tr("No"), tr("Espirales"), tr("Corazones"), tr("Estrellas"), tr("Apretados"), tr("Puntos")}, int(f.mark + 0.5), [put](int i) { put(&art::Face::mark, i); });
        choice(tr("Marca de enfado"), {tr("No"), tr("Sí")}, f.vein > 0.5, [put](int i) { put(&art::Face::vein, i); });
    });
    GtkWidget* name = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(name), tr("Nombre"));
    row(tr("Guardar personaje"), name);
    button(tr("Guardar personaje en mi biblioteca"), [this, name] {
        const std::string title = gtk_editable_get_text(GTK_EDITABLE(name));
        const std::string file = fileName(title, tr("el personaje"));
        const art::Node* r = scene().find(scene().unitOf(node_));
        if (!r || !r->body) return;
        art::Json o = art::Json::object();
        o.set("name", title); o.set("kind", "character"); o.set("rig", r->rig); o.set("body", r->body->toJson());
        art::fs::create_directories(userLibrary() / "characters");
        art::writeFile(userLibrary() / "characters" / art::pathFromUtf8(file), o.dump());
        libraryChanged("characters");
        for (const auto& [image, a] : r->body->images) {  // sus tatuajes con imagen
            art::fs::create_directories(userLibrary() / "images");
            art::writeFile(userLibrary() / art::pathFromUtf8(image), a->bytes);
        }
        message(tr("Personaje guardado: está en la biblioteca, en «Guardados por mí», para todos tus cómics"));
        rebuildProperties();
    });
}
// Posición y giro de lo elegido o, sin nada elegido, de la cámara.
void Window::placeProperties() {
    const art::Node* n = look().find(node_);
    if (n && n->made) n = look().find(scene().unitOf(node_));   // una puerta no se mueve suelta
    const art::Id id = n ? n->id : 0;
    GtkWidget* t = gtk_label_new(n ? trName(n->name).c_str() : tr("Cámara"));
    gtk_widget_add_css_class(t, "heading");
    gtk_label_set_xalign(GTK_LABEL(t), 0);
    gtk_label_set_ellipsize(GTK_LABEL(t), PANGO_ELLIPSIZE_END);
    gtk_box_append(GTK_BOX(place_), t);
    if (n && n->building && n->building->kind == "terreno") {
        placeSpin_ = {};
        GtkWidget* l = gtk_label_new(tr("El terreno va siempre en el centro de la escena. Sus zonas se mueven en «Editar terreno…»."));
        gtk_label_set_wrap(GTK_LABEL(l), TRUE);
        gtk_label_set_xalign(GTK_LABEL(l), 0);
        gtk_label_set_max_width_chars(GTK_LABEL(l), 30);
        gtk_box_append(GTK_BOX(place_), l);
        return;
    }
    GtkWidget* g = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(g), 4);
    gtk_grid_set_column_spacing(GTK_GRID(g), 6);
    gtk_box_append(GTK_BOX(place_), g);
    const auto cell = [&](int i, const char* label, double step, int digits, double limit, std::function<void(double)> f) {
        GtkWidget* l = gtk_label_new(label);
        gtk_label_set_xalign(GTK_LABEL(l), 0);
        gtk_label_set_width_chars(GTK_LABEL(l), i < 3 ? 5 : 8);
        GtkWidget* s = gtk_spin_button_new_with_range(-limit, limit, step);
        gtk_spin_button_set_digits(GTK_SPIN_BUTTON(s), guint(digits));
        gtk_editable_set_width_chars(GTK_EDITABLE(s), 6);
        gtk_editable_set_max_width_chars(GTK_EDITABLE(s), 6);
        gtk_widget_set_hexpand(s, TRUE);
        onChange(s, "value-changed", [this, s, i, f = std::move(f)] {
            if (building_) return;
            guarded([&] { edit(("sitio" + std::to_string(i)).c_str(), [&] { f(gtk_spin_button_get_value(GTK_SPIN_BUTTON(s))); }); updatePlace(); refresh(true); });
        });
        gtk_grid_attach(GTK_GRID(g), l, i / 3 * 2, i % 3, 1, 1);
        gtk_grid_attach(GTK_GRID(g), s, i / 3 * 2 + 1, i % 3, 1, 1);
        placeSpin_[size_t(i)] = s;
    };
    double Vec3::*const xyz[] = {&Vec3::x, &Vec3::y, &Vec3::z};
    if (!n) {
        const char* names[] = {tr("X (m)"), tr("Y (m)"), tr("Z (m)"), tr("Mira a X"), tr("Mira a Y"), tr("Mira a Z")};
        for (int i = 0; i < 6; ++i) cell(i, names[i], 0.1, 2, 10000, [this, i, m = xyz[i % 3]](double v) {
            Vec3 eye = panel()->camera.pose.pos, to = panel()->target;
            (i < 3 ? eye : to).*m = v;
            if (art::length(eye - to) < 0.05) throw std::runtime_error(tr("la cámara no puede estar en el punto que mira"));
            panel()->camera.pose = art::Camera::lookAt(eye, to);
            panel()->target = to;
        });
        updatePlace();
        GtkWidget* all = gtk_button_new_with_label(tr("Ver toda la escena en los planos"));
        gtk_widget_set_tooltip_text(all, tr("Encuadra las tres vistas; en la playa, hasta la orilla (también con doble clic en el vacío)"));
        onChange(all, "clicked", [this] { fitPlan(0); });
        gtk_box_append(GTK_BOX(place_), all);
        return;
    }
    const char* names[] = {tr("X (m)"), tr("Y (m)"), tr("Z (m)"), tr("Giro X (°)"), tr("Giro Y (°)"), tr("Giro Z (°)")};
    placeEuler_ = std::make_shared<Vec3>();
    for (int i = 0; i < 3; ++i) cell(i, names[i], 0.05, 2, 10000, [this, id, m = xyz[i]](double v) { if (art::Node* q = scene().find(id)) q->local.pos.*m = v; });
    for (int i = 0; i < 3; ++i) cell(i + 3, names[i + 3], 5, 1, 360, [this, id, m = xyz[i], e = placeEuler_](double v) {
        // Con esqueleto, los giros se cuentan desde la postura de reposo.
        (*e).*m = v;
        const art::Node* n = look().find(id);
        if (!n) return;
        const art::Rig* bones = n->parent ? rig(id) : nullptr;
        const art::Joint* joint = bones ? bones->joint(n->name) : nullptr;
        const Vec3 keep = *e;
        scene().find(id)->local.rot = ((joint ? joint->rest : art::Quat{}) * art::Quat::euler(art::rad(e->x), art::rad(e->y), art::rad(e->z))).normalized();
        if (bones && limits_ && art::limitJoint(scene(), id, *bones)) { message(tr("Tope de la articulación")); *e = {1e9, 0, 0}; }
        else *e = keep;
    });
    updatePlace();
    if (isPiece(id)) return;
    GtkWidget* b = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_box_set_homogeneous(GTK_BOX(b), TRUE);
    const auto quick = [&](const char* label, const char* tip, std::function<void()> f) {
        GtkWidget* k = gtk_button_new_with_label(label);
        gtk_widget_set_tooltip_text(k, tip);
        onChange(k, "clicked", [this, f = std::move(f)] { guarded(f); });
        gtk_box_append(GTK_BOX(b), k);
    };
    quick(tr("Al suelo"), tr("Lo apoya en lo que tenga debajo"), [this, id] {
        Vec3 lo, hi;
        if (!scene().bounds(id, lo, hi)) return;
        art::Scene rest = scene();
        rest.find(id)->visible = false;
        art::Camera down;
        down.ortho = true;
        down.orthoHeight = 1;
        const Vec3 from{(lo.x + hi.x) / 2, (lo.y + hi.y) / 2, lo.z + std::min(0.3, (hi.z - lo.z) / 2)};
        down.pose = art::Camera::lookAt(from, from - Vec3{0, 0, 1}, {0, 1, 0});
        down.nearZ = 0;
        for (const art::Node& q : std::vector<art::Node>(rest.nodes())) if (q.locked) rest.find(q.id)->locked = false;   // el suelo también cuenta
        const art::Hit hit = art::pick(rest, down, 100, 100, 50, 50);
        const Vec3 d{0, 0, (hit.node ? hit.point.z : 0) - lo.z};
        edit("", [&] { art::Node* q = scene().find(id); q->local.pos = q->local.pos + (q->parent ? scene().worldMatrix(q->parent).rigidInverse().rotate(d) : d); });
        updatePlace();
        refresh(true);
        message(hit.node ? tr("Apoyado en ") + trName(look().find(hit.node)->name) : std::string(tr("Apoyado en el suelo")));
    });
    quick(tr("Girar 90°"), tr("Un cuarto de vuelta sobre sí mismo"), [this, id] { edit("", [&] { scene().rotateWorld(id, {0, 0, 1}, art::kPi / 2); }); updatePlace(); refresh(true); });
    quick(tr("Encuadrar"), tr("Encuadra las tres vistas en este elemento (también con doble clic en ellas)"), [this, id] { fitPlan(art::groupOf(scene(), id)); });
    gtk_box_append(GTK_BOX(place_), b);
}
void Window::updatePlace() {
    if (!inScene_ || !panel() || !placeSpin_[0]) return;
    const bool was = std::exchange(building_, true);
    const auto put = [&](size_t i, double v) { if (std::fabs(gtk_spin_button_get_value(GTK_SPIN_BUTTON(placeSpin_[i])) - v) > 1e-9) gtk_spin_button_set_value(GTK_SPIN_BUTTON(placeSpin_[i]), v); };
    const auto all = [&](const Vec3& a, const Vec3& b) { put(0, a.x); put(1, a.y); put(2, a.z); put(3, b.x); put(4, b.y); put(5, b.z); };
    const art::Node* n = look().find(whole(node_));
    if (!n) all(panel()->camera.pose.pos, panel()->target);
    else if (placeEuler_) {
        const art::Rig* bones = n->parent ? rig(n->id) : nullptr;
        const art::Joint* joint = bones ? bones->joint(n->name) : nullptr;
        const art::Quat rest = joint ? joint->rest : art::Quat{};
        // Un mismo giro se puede escribir de varias formas: si los números puestos siguen valiendo, no se tocan.
        const Vec3 e = *placeEuler_;
        const art::Quat now = (rest.conj() * n->local.rot).normalized(), typed = e.x > 1e8 ? now * art::Quat::axisAngle({1, 0, 0}, 1) : art::Quat::euler(art::rad(e.x), art::rad(e.y), art::rad(e.z)).normalized();
        if (std::fabs(now.w * typed.w + now.x * typed.x + now.y * typed.y + now.z * typed.z) < 1 - 1e-12) *placeEuler_ = now.toEuler() * (180 / art::kPi);
        all(n->local.pos, *placeEuler_);
    }
    building_ = was;
}
void Window::sceneProperties() {
    button(tr("← Volver a la página"), [this] { leaveScene(); });
    const Panel& p = *panel();
    art::Scene& s = scene();
    GtkWidget* name = gtk_entry_new();
    gtk_editable_set_text(GTK_EDITABLE(name), s.name.c_str());
    onChange(name, "changed", [this, name] { guarded([&] { edit("nombre", [&] { scene().name = gtk_editable_get_text(GTK_EDITABLE(name)); }); }); });
    row(tr("Escena"), name);
    shelfButtons();
    heading(tr("Elemento"));
    std::vector<std::string> names{tr("(ninguno)")};
    std::vector<art::Id> ids{0};
    std::unordered_map<art::Id, int> depth;
    int sel = 0;
    // Todos los conjuntos y, del elegido, también sus piezas.
    const art::Id open = node_ ? topOf(s, node_) : 0;
    const std::function<void(art::Id)> list = [&](art::Id parent) {
        for (const art::Node& n : s.nodes()) {
            if (n.parent != parent) continue;
            if (n.made && art::openingOf(s, n.id) != n.id) { list(n.id); continue; }  // de un edificio, solo puertas y ventanas
            depth[n.id] = !parent ? 0 : depth.count(parent) ? depth[parent] + 1 : 1;
            if (n.id == node_) sel = int(ids.size());
            ids.push_back(n.id);
            names.push_back(std::string(size_t(depth[n.id]) * 3, ' ') + trName(n.name));
            if (parent || n.id == open) list(n.id);
        }
    };
    list(0);
    choice(tr("Seleccionado"), names, sel, [this, ids](int i) { node_ = ids[size_t(i)]; rebuildProperties(); refresh(false); });
    if (s.find(node_)) unitControls();
    poseControls();
    bodyControls();
    if (s.find(node_)) { creatureControls(); buildingControls(); objectControls(); }
    if (const art::Node* n = s.find(node_); n && !n->made) {
        const auto axis = [&](const char* l, double v, double lo, double hi, double step, int digits, std::function<void(art::Node&, double)> f) {
            spin(l, v, lo, hi, step, digits, [this, f = std::move(f)](double x) { if (art::Node* q = scene().find(node_)) f(*q, x); });
        };
        if (n->shape.type != art::ShapeType::None) {
            const bool medida = n->shape.type != art::ShapeType::Sculpt;
            const Vec3 d = n->shape.dims;
            const bool ball = n->shape.type == art::ShapeType::Ball;
            if (medida) axis(ball ? tr("Radio (m)") : tr("Medida 1 (m)"), d.x, 0.005, 500, 0.01, 3, [](art::Node& q, double v) { q.shape.dims.x = v; });
            if (ball) {
                slider(tr("Aplastamiento"), d.y, 0, 0.8, 0.02, 2, [this](double v) { if (art::Node* q = scene().find(node_)) q->shape.dims.y = v; });
                slider(tr("Alargamiento"), d.z, 0, 1, 0.02, 2, [this](double v) { if (art::Node* q = scene().find(node_)) q->shape.dims.z = v; });
            } else if (medida) axis(tr("Medida 2 (m)"), d.y, 0.005, 500, 0.01, 3, [](art::Node& q, double v) { q.shape.dims.y = v; });
            if (medida && !ball && n->shape.type != art::ShapeType::Plane && n->shape.type != art::ShapeType::Torus) axis(tr("Medida 3 (m)"), d.z, 0.005, 500, 0.01, 3, [](art::Node& q, double v) { q.shape.dims.z = v; });
            color(tr("Color"), n->color, [this](art::Color c) { if (art::Node* q = scene().find(node_)) q->color = c; });
            std::vector<std::string> looks;
            int now = 0;
            for (const auto& [key, label] : art::patternNames()) { if (n->pattern == key) now = int(looks.size()); looks.push_back(label); }
            choice(tr("Dibujo"), looks, now, [this](int i) { edit("", [&] { if (art::Node* q = scene().find(node_)) q->pattern = art::patternNames()[size_t(i)].first; }); rebuildProperties(); refresh(false); });
            if (now) {
                axis(tr("Tamaño del dibujo"), n->patternSize, 0.01, 100, 0.05, 2, [](art::Node& q, double v) { q.patternSize = v; });
                color(tr("Segundo color"), n->second, [this](art::Color c) { if (art::Node* q = scene().find(node_)) q->second = c; });
            }
            slider(tr("Brillo"), n->shine, 0, 1, 0.05, 2, [this](double v) { if (art::Node* q = scene().find(node_)) q->shine = v; });
            check(tr("Da luz"), n->lamp != nullptr, [this](bool v) {
                art::Node* q = scene().find(node_);
                if (!q) return;
                if (!v) q->lamp.reset();
                else if (!q->lamp) { art::Lamp l; l.color = q->color; q->lamp = std::make_shared<const art::Lamp>(l); scene().lamps = true; }
            }, true);
            if (n->lamp) {
                const auto lamp = [this](const std::function<void(art::Lamp&)>& f) {
                    art::Node* q = scene().find(node_);
                    if (!q || !q->lamp) return;
                    art::Lamp l = *q->lamp;
                    f(l);
                    q->lamp = std::make_shared<const art::Lamp>(l);
                };
                slider(tr("Potencia"), n->lamp->power, 0, 5, 0.1, 1, [lamp](double v) { lamp([&](art::Lamp& l) { l.power = v; }); });
                spin(tr("Alcance (m)"), n->lamp->reach, 0.1, 200, 0.5, 1, [lamp](double v) { lamp([&](art::Lamp& l) { l.reach = v; }); });
                spin(tr("Abertura (°, 0 = a todos lados)"), n->lamp->cone, 0, 180, 5, 0, [lamp](double v) { lamp([&](art::Lamp& l) { l.cone = v; }); });
                color(tr("Color de la luz"), n->lamp->color, [lamp](art::Color c) { lamp([&](art::Lamp& l) { l.color = c; }); });
            }
            check(tr("Línea de contorno"), n->inked, [this](bool v) { if (art::Node* q = scene().find(node_)) q->inked = v; });
        }
        if (!n->parent && !n->building) check(tr("Articulado"), n->jointed, [this](bool v) { if (art::Node* q = scene().find(node_)) q->jointed = v; });
        if (!isLand(n->id)) check(tr("Bloqueado para el ratón"), n->locked, [this](bool v) { if (art::Node* q = scene().find(node_)) q->locked = v; });
        check(tr("Visible"), n->visible, [this](bool v) { if (art::Node* q = scene().find(node_)) q->visible = v; });
    }
    section(tr("Tiempo"), [&] {
        const std::pair<const char*, art::Weather> list[] = {{tr("Despejado"), {}}, {tr("Nublado"), {0, 0, 0, 0.9, 0, 0}}, {tr("Lluvia"), {0.6, 0, 0, 0, 0.25, 0}}, {tr("Tormenta"), {1, 0, 0.2, 0, 0.6, 0.15}}, {tr("Nieve"), {0, 0.6, 0, 0, 0.15, 0}},
            {tr("Niebla"), {0, 0, 0.65, 0, 0, 0}}, {tr("Noche clara"), {0, 0, 0, 0, 0, 0.85}}, {tr("Noche de lluvia"), {0.7, 0, 0, 0, 0.25, 0.7}}};
        std::vector<std::string> titles{tr("Elegir…")};
        for (const auto& w : list) titles.push_back(w.first);
        choice(tr("Poner tiempo"), titles, 0, [this, list = std::vector<std::pair<const char*, art::Weather>>(std::begin(list), std::end(list))](int i) {
            if (i <= 0) return;
            edit("", [&] { scene().weather = list[size_t(i - 1)].second; });
            rebuildProperties(); refresh(false);
        });
        const art::Weather w = s.weather;
        const auto put = [this](const char* label, double v, double lo, double art::Weather::*m) { slider(label, v, lo, 1, 0.05, 2, [this, m](double x) { scene().weather.*m = std::fabs(x) < 0.001 ? 0 : x; }); };
        put(tr("Lluvia"), w.rain, 0, &art::Weather::rain); put(tr("Nieve"), w.snow, 0, &art::Weather::snow); put(tr("Niebla"), w.fog, 0, &art::Weather::fog);
        put(tr("Nubes"), w.cloud, 0, &art::Weather::cloud); put(tr("Viento"), w.wind, -1, &art::Weather::wind); put(tr("Noche"), w.night, 0, &art::Weather::night);
        check(tr("Luces encendidas"), s.lamps, [this](bool v) { scene().lamps = v; });
    });
    section(tr("Dibujo del fondo"), [&] {
        note(tr("En los estilos «Tinta y color plano» y «Bolígrafo con tramas»: casas, calles y lo que queda lejos, con trazo más suelto y menos detalle. En 0, como lo cercano."));
        slider(tr("Soltura"), s.loose, 0, 1, 0.05, 2, [this](double v) { scene().loose = v; });
    });
    section(tr("Cielo, cámara y luz"), [&] {
    color(tr("Arriba"), s.skyTop, [this](art::Color c) { scene().skyTop = c; });
    color(tr("Abajo"), s.skyBottom, [this](art::Color c) { scene().skyBottom = c; });
    spin(tr("Campo visual (°)"), p.camera.fovY * 180 / art::kPi, 5, 120, 1, 1, [this](double v) { panel()->camera.fovY = art::rad(v); });
    if (!s.lights.empty()) {
        heading(tr("Luz principal"));
        const Vec3 l = art::normalized(s.lights[0].toLight);
        auto az = std::make_shared<double>(art::det::atan2(l.y, l.x) * 180 / art::kPi);
        auto el = std::make_shared<double>(art::det::atan2(l.z, std::sqrt(l.x * l.x + l.y * l.y)) * 180 / art::kPi);
        const auto aim = [this, az, el] {
            const auto [sa, ca] = art::det::sincos(art::rad(*az));
            const auto [se, ce] = art::det::sincos(art::rad(*el));
            scene().lights[0].toLight = {ca * ce, sa * ce, se};
        };
        spin(tr("Dirección (°)"), *az, -180, 180, 5, 0, [az, aim](double v) { *az = v; aim(); });
        spin(tr("Altura (°)"), *el, 2, 90, 5, 0, [el, aim](double v) { *el = v; aim(); });
        spin(tr("Intensidad"), s.lights[0].intensity, 0, 5, 0.1, 1, [this](double v) { scene().lights[0].intensity = v; });
        check(tr("Sombras"), s.lights[0].shadows, [this](bool v) { scene().lights[0].shadows = v; });
    }
    });
}
