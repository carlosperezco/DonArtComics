#include "terrainpad.hpp"
#include <algorithm>
#include <cmath>
#include "widgets.hpp"
using art::LandItem;
using art::Point2;
using Kind = art::LandItem::Kind;
namespace {
struct ToolName { const char *label, *tip; };
const ToolName kTools[] = {{"Elegir y mover", "Elige una zona o una calle y arrastra sus puntos"},
                           {"Zona", "Un clic en cada esquina; se cierra con doble clic, con un clic en el primer punto o con Intro"},
                           {"Mar u horizonte", "Se marca solo la orilla: todo lo que queda a un lado llega hasta el horizonte"},
                           {"Calle o camino", "Un clic en cada punto del recorrido; se termina con doble clic o con Intro"},
                           {"Paso de cebra", "Un clic sobre la calle"}};
void ink(cairo_t* cr, const art::Color& c, double k = 1) { cairo_set_source_rgb(cr, c.r / 255.0 * k, c.g / 255.0 * k, c.b / 255.0 * k); }
art::Color colorOf(const LandItem& i) { return i.tinted ? i.color : art::landMaterial(i.material).color; }
}  // namespace

void TerrainPad::open(Start s) { new TerrainPad(std::move(s)); }
TerrainPad::~TerrainPad() { worker_.reset(); }
TerrainPad::TerrainPad(Start s) : start_(std::move(s)), pad_(start_.land) {
    saved_ = state();
    like_[int(Tool::Zone)].material = "tierra";
    LandItem& sea = like_[int(Tool::Beyond)];
    sea.kind = Kind::Beyond; sea.material = "agua"; sea.edge = 2; sea.edgeMaterial = "arena_mojada"; sea.curved = true;
    LandItem& road = like_[int(Tool::Road)];
    road.kind = Kind::Road; road.material = "asfalto";
    worker_ = std::make_unique<Worker<art::Image>>();

    win_ = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(win_), (std::string(tr("Editor de terreno — ")) + kAppName).c_str());
    gtk_window_set_default_size(GTK_WINDOW(win_), 1320, 860);
    gtk_window_set_transient_for(GTK_WINDOW(win_), start_.parent);
    gtk_window_set_modal(GTK_WINDOW(win_), TRUE);            // la escena no cambia mientras se dibuja
    gtk_window_set_destroy_with_parent(GTK_WINDOW(win_), TRUE);
    gtk_window_set_icon_name(GTK_WINDOW(win_), kAppDir);
    g_object_set_data_full(G_OBJECT(win_), "terrainpad", this, [](gpointer p) { delete static_cast<TerrainPad*>(p); });
    const auto margins = [](GtkWidget* w, int m) { for (const auto side : {gtk_widget_set_margin_start, gtk_widget_set_margin_end, gtk_widget_set_margin_top, gtk_widget_set_margin_bottom}) side(w, m); };
    const auto heading = [](GtkWidget* box, const char* text) {
        GtkWidget* l = gtk_label_new(text);
        gtk_widget_add_css_class(l, "heading");
        gtk_label_set_xalign(GTK_LABEL(l), 0);
        gtk_widget_set_margin_top(l, 6);
        gtk_box_append(GTK_BOX(box), l);
        return l;
    };
    GtkWidget* root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    GtkWidget* main = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_vexpand(main, TRUE);
    gtk_box_append(GTK_BOX(root), main);

    // Izquierda: herramientas y materiales
    GtkWidget* left = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    margins(left, 8);
    gtk_widget_set_size_request(left, 210, -1);
    heading(left, tr("Dibujar"));
    building_ = true;
    for (int i = 0; i < 5; ++i) {
        GtkWidget* b = tools_[i] = gtk_toggle_button_new_with_label(tr(kTools[i].label));
        if (i) gtk_toggle_button_set_group(GTK_TOGGLE_BUTTON(b), GTK_TOGGLE_BUTTON(tools_[0]));
        gtk_widget_set_tooltip_text(b, tr(kTools[i].tip));
        onChange(b, "toggled", [this, b, i] { if (!building_ && gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(b))) pick(Tool(i)); });
        gtk_box_append(GTK_BOX(left), b);
    }
    title_ = heading(left, tr("Material"));
    gtk_label_set_ellipsize(GTK_LABEL(title_), PANGO_ELLIPSIZE_END);
    gtk_label_set_max_width_chars(GTK_LABEL(title_), 22);
    GtkWidget* mats = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    for (const art::LandMaterial& m : art::landMaterials()) {
        GtkWidget* b = gtk_toggle_button_new();
        gtk_widget_add_css_class(b, "flat");
        GtkWidget* line = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
        GtkWidget* dot = gtk_drawing_area_new();
        gtk_widget_set_size_request(dot, 34, 18);
        gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(dot), [](GtkDrawingArea*, cairo_t* cr, int w, int h, gpointer p) {
            const auto* q = static_cast<const art::LandMaterial*>(p);
            cairo_rectangle(cr, 0.5, 0.5, w - 1, h - 1);
            ink(cr, q->color); cairo_fill_preserve(cr);
            ink(cr, q->color, 0.55); cairo_set_line_width(cr, 1); cairo_stroke(cr);
        }, const_cast<art::LandMaterial*>(&m), nullptr);
        gtk_box_append(GTK_BOX(line), dot);
        gtk_box_append(GTK_BOX(line), gtk_label_new(tr(m.label)));
        gtk_button_set_child(GTK_BUTTON(b), line);
        onChange(b, "toggled", [this, key = std::string(m.key)] { if (!building_) useMaterial(key); });
        swatches_.push_back({m.key, b});
        gtk_box_append(GTK_BOX(mats), b);
    }
    GtkWidget* sm = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sm), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(sm), mats);
    gtk_widget_set_vexpand(sm, TRUE);
    gtk_box_append(GTK_BOX(left), sm);
    gtk_box_append(GTK_BOX(main), left);

    // Centro: el plano
    area_ = gtk_drawing_area_new();
    gtk_widget_set_hexpand(area_, TRUE); gtk_widget_set_vexpand(area_, TRUE);
    gtk_widget_set_size_request(area_, 420, 360);
    gtk_widget_set_focusable(area_, TRUE);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(area_), [](GtkDrawingArea*, cairo_t* cr, int w, int h, gpointer p) { static_cast<TerrainPad*>(p)->draw(cr, w, h); }, this, nullptr);
    GtkWidget* middle = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_box_append(GTK_BOX(middle), area_);
    hint_ = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(hint_), 0);
    gtk_label_set_wrap(GTK_LABEL(hint_), TRUE);
    gtk_label_set_lines(GTK_LABEL(hint_), 2);
    gtk_label_set_ellipsize(GTK_LABEL(hint_), PANGO_ELLIPSIZE_END);
    gtk_widget_set_size_request(hint_, -1, 38);          // dos líneas: que el plano no salte
    gtk_widget_set_margin_top(hint_, 6); gtk_widget_set_margin_start(hint_, 4); gtk_widget_set_margin_end(hint_, 4);
    gtk_box_append(GTK_BOX(middle), hint_);
    gtk_box_append(GTK_BOX(main), middle);
    GtkGesture* d = gtk_gesture_drag_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(d), 0);
    g_signal_connect(d, "drag-begin", G_CALLBACK((+[](GtkGestureDrag* g, double x, double y, gpointer p) {
        auto* q = static_cast<TerrainPad*>(p);
        gtk_widget_grab_focus(q->area_);
        q->startX_ = q->mouseX_ = x; q->startY_ = q->mouseY_ = y;
        q->startCenter_ = q->center_;
        q->panning_ = gtk_gesture_single_get_current_button(GTK_GESTURE_SINGLE(g)) != 1;
        if (q->panning_) return;
        // Doble clic: otro clic enseguida y en el mismo sitio.
        int wait = 400;
        g_object_get(gtk_settings_get_default(), "gtk-double-click-time", &wait, nullptr);
        const guint32 now = guint32(g_get_monotonic_time() / 1000);
        const bool twice = now - q->lastTime_ < guint32(wait) && std::hypot(x - q->lastX_, y - q->lastY_) < 6;
        q->lastTime_ = twice ? 0 : now;
        q->lastX_ = x; q->lastY_ = y;
        q->pad_.press(q->frame().toPlan(x, y), q->reach(), twice);
        if (q->pad_.tool() == Tool::Select && q->pad_.chosen() < 0) q->panning_ = true;       // en lo vacío, se mueve la vista
        q->changed(true);
    })), this);
    g_signal_connect(d, "drag-update", G_CALLBACK((+[](GtkGestureDrag*, double dx, double dy, gpointer p) {
        auto* q = static_cast<TerrainPad*>(p);
        const PlanFrame f = q->frame();
        q->mouseX_ = q->startX_ + dx; q->mouseY_ = q->startY_ + dy;
        if (q->panning_) { q->center_ = {q->startCenter_.x - dx / f.scale(), q->startCenter_.y + dy / f.scale()}; gtk_widget_queue_draw(q->area_); return; }
        q->pad_.drag(f.toPlan(q->mouseX_, q->mouseY_));
        q->changed(false);
    })), this);
    g_signal_connect(d, "drag-end", G_CALLBACK((+[](GtkGestureDrag*, double, double, gpointer p) {
        auto* q = static_cast<TerrainPad*>(p);
        if (!std::exchange(q->panning_, false)) { q->pad_.release(); q->changed(false); }
    })), this);
    gtk_widget_add_controller(area_, GTK_EVENT_CONTROLLER(d));
    GtkEventController* mo = gtk_event_controller_motion_new();
    g_signal_connect(mo, "motion", G_CALLBACK((+[](GtkEventControllerMotion*, double x, double y, gpointer p) {
        auto* q = static_cast<TerrainPad*>(p);
        q->mouseX_ = x; q->mouseY_ = y;
        if (!q->pad_.drawing()) return;
        q->pad_.move(q->frame().toPlan(x, y), q->reach());
        gtk_widget_queue_draw(q->area_);
    })), this);
    gtk_widget_add_controller(area_, mo);
    GtkEventController* sc = gtk_event_controller_scroll_new(GTK_EVENT_CONTROLLER_SCROLL_VERTICAL);
    g_signal_connect(sc, "scroll", G_CALLBACK((+[](GtkEventControllerScroll*, double, double dy, gpointer p) -> gboolean {
        auto* q = static_cast<TerrainPad*>(p);
        const Point2 at = q->frame().toPlan(q->mouseX_, q->mouseY_);     // lo que hay bajo el ratón no se mueve
        const double was = q->metres_;
        q->metres_ = std::clamp(was * std::pow(1.12, dy), 2.0, 2500.0);
        const double k = q->metres_ / was;
        q->center_ = {at.x + (q->center_.x - at.x) * k, at.y + (q->center_.y - at.y) * k};
        gtk_widget_queue_draw(q->area_);
        return TRUE;
    })), this);
    gtk_widget_add_controller(area_, sc);

    // Derecha: vista previa, propiedades y lista
    GtkWidget* right = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    margins(right, 8);
    gtk_widget_set_size_request(right, 360, -1);
    gtk_widget_set_hexpand(right, FALSE);
    heading(right, tr("Así queda en el panel"));
    image_ = gtk_picture_new();
    gtk_picture_set_can_shrink(GTK_PICTURE(image_), TRUE);
    gtk_widget_set_size_request(image_, 360, std::clamp(int(360 / start_.aspect), 120, 300));
    gtk_box_append(GTK_BOX(right), image_);
    props_ = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    GtkWidget* rest = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_box_append(GTK_BOX(rest), props_);
    heading(rest, tr("En este terreno, de arriba abajo"));
    list_ = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_box_append(GTK_BOX(rest), list_);
    GtkWidget* sl = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sl), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(sl), rest);
    gtk_widget_set_vexpand(sl, TRUE);
    gtk_box_append(GTK_BOX(right), sl);
    if (!start_.old.empty()) {
        std::string names;
        for (const std::string& n : start_.old) names += (names.empty() ? "" : ", ") + trName(n);
        drop_ = gtk_check_button_new_with_label((tr("Quitar el suelo anterior (") + names + ")").c_str());
        gtk_check_button_set_active(GTK_CHECK_BUTTON(drop_), TRUE);
        onChange(drop_, "toggled", [this] { refreshPreview(); });
        gtk_box_append(GTK_BOX(right), drop_);
    }
    gtk_box_append(GTK_BOX(main), right);

    // Abajo
    GtkWidget* foot = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    margins(foot, 8);
    const auto button = [&](const char* label, const char* tip, std::function<void()> f) {
        GtkWidget* b = gtk_button_new_with_label(label);
        gtk_widget_set_tooltip_text(b, tip);
        onChange(b, "clicked", std::move(f));
        gtk_box_append(GTK_BOX(foot), b);
        return b;
    };
    undo_ = button(tr("Deshacer"), tr("Ctrl+Z"), [this] { pad_.undo(); changed(true); });
    redo_ = button(tr("Rehacer"), tr("Ctrl+Mayús+Z"), [this] { pad_.redo(); changed(true); });
    button(tr("Ver todo"), tr("Encuadra lo dibujado y la escena"), [this] { showAll(); });
    GtkWidget* snap = gtk_check_button_new_with_label(tr("Ajustar a 1 m"));
    gtk_widget_set_tooltip_text(snap, tr("Los puntos caen en la cuadrícula de un metro"));
    onChange(snap, "toggled", [this, snap] { pad_.grid = gtk_check_button_get_active(GTK_CHECK_BUTTON(snap)) ? 1 : 0; });
    gtk_box_append(GTK_BOX(foot), snap);
    GtkWidget* gap = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_hexpand(gap, TRUE);
    gtk_box_append(GTK_BOX(foot), gap);
    button(tr("Cancelar"), tr("Cierra sin cambiar la escena"), [this] { close(); });
    button(tr("Aplicar"), tr("Lo pone en la escena y sigue aquí"), [this] { apply(); });
    GtkWidget* ok = button(tr("Aplicar y cerrar"), tr("Lo pone en la escena"), [this] { if (apply()) gtk_window_destroy(GTK_WINDOW(win_)); });
    gtk_widget_add_css_class(ok, "suggested-action");
    gtk_box_append(GTK_BOX(root), foot);
    gtk_window_set_child(GTK_WINDOW(win_), root);

    GtkEventController* keys = gtk_event_controller_key_new();
    gtk_event_controller_set_propagation_phase(keys, GTK_PHASE_CAPTURE);
    g_signal_connect(keys, "key-pressed", G_CALLBACK((+[](GtkEventControllerKey*, guint k, guint, GdkModifierType m, gpointer p) -> gboolean { return static_cast<TerrainPad*>(p)->key(k, m); })), this);
    gtk_widget_add_controller(win_, keys);
    g_signal_connect(win_, "close-request", G_CALLBACK((+[](GtkWindow*, gpointer p) -> gboolean { static_cast<TerrainPad*>(p)->close(); return TRUE; })), this);
    building_ = false;
    pick(start_.fresh ? Tool::Zone : Tool::Select);
    gtk_window_present(GTK_WINDOW(win_));
    gtk_widget_grab_focus(area_);
}
std::string TerrainPad::state() const { return pad_.land().toJson().dump(); }
void TerrainPad::close() {
    if (state() == saved_ && !pad_.drawing()) { gtk_window_destroy(GTK_WINDOW(win_)); return; }
    GtkAlertDialog* a = gtk_alert_dialog_new("%s", tr("¿Pongo en la escena los cambios del terreno?"));
    const char* const options[] = {tr("Seguir dibujando"), tr("Descartarlos"), tr("Aplicar y cerrar"), nullptr};
    gtk_alert_dialog_set_buttons(a, options);
    gtk_alert_dialog_set_cancel_button(a, 0);
    gtk_alert_dialog_set_default_button(a, 2);
    gtk_alert_dialog_choose(a, GTK_WINDOW(win_), nullptr, [](GObject* o, GAsyncResult* r, gpointer w) {
        const int n = gtk_alert_dialog_choose_finish(GTK_ALERT_DIALOG(o), r, nullptr);
        auto* q = static_cast<TerrainPad*>(g_object_get_data(G_OBJECT(w), "terrainpad"));
        if (q && n == 1) gtk_window_destroy(GTK_WINDOW(q->win_));
        if (q && n == 2 && q->apply()) gtk_window_destroy(GTK_WINDOW(q->win_));
        g_object_unref(w);
    }, g_object_ref(win_));
    g_object_unref(a);
}
bool TerrainPad::apply() {
    if (pad_.drawing() && !pad_.finish()) { changed(true); return false; }      // lo que esté a medias se termina
    try { start_.apply(pad_.land(), dropOld()); }
    catch (const std::exception& e) { message_ = e.what(); hint(); return false; }
    saved_ = state();
    if (drop_ && dropOld()) { gtk_widget_set_visible(drop_, FALSE); }
    changed(true);
    message_ = tr("Puesto en la escena");
    hint();
    return true;
}
PlanFrame TerrainPad::frame() const {
    PlanFrame f;
    f.w = std::max(1, gtk_widget_get_width(area_)); f.h = std::max(1, gtk_widget_get_height(area_));
    f.center = center_;
    f.metres = metres_;
    return f;
}
void TerrainPad::showAll() {
    Point2 lo{1e300, 1e300}, hi{-1e300, -1e300};
    const auto take = [&](const Point2& p) { lo = {std::min(lo.x, p.x), std::min(lo.y, p.y)}; hi = {std::max(hi.x, p.x), std::max(hi.y, p.y)}; };
    for (const LandItem& i : pad_.land().items) for (const Point2& p : i.points) take(p);
    if (start_.scene)
        for (const art::PlanGroup& g : start_.scene->groups) if (!g.floor && g.kind != art::PlanGroup::Kind::Ground) { take(g.lo[0]); take(g.hi[0]); }
    if (start_.eye.on) { take(start_.eye.pos); take(start_.eye.to); }
    if (!(lo.x <= hi.x)) { lo = {-12, -12}; hi = {12, 12}; }
    center_ = {(lo.x + hi.x) / 2, (lo.y + hi.y) / 2};
    const PlanFrame f = frame();
    framed_ = f.w > 40;
    metres_ = std::clamp(std::max((hi.y - lo.y) * 1.2, (hi.x - lo.x) * 1.15 * f.h / f.w), 16.0, 2500.0);
    gtk_widget_queue_draw(area_);
}
void TerrainPad::pick(Tool t) {
    pad_.setTool(t);
    if (t != Tool::Select) pad_.prepare(like_[int(t)]);
    message_.clear();
    changed(true);
}
void TerrainPad::changed(bool full) {
    if (const std::string m = pad_.takeMessage(); !m.empty()) message_ = m;
    else if (full) message_.clear();
    if (full) rebuild();
    hint();
    gtk_widget_queue_draw(area_);
    refreshPreview();
}
void TerrainPad::hint() {
    const bool zone = pad_.draft().kind == Kind::Zone;
    std::string s;
    if (!message_.empty()) s = message_;
    else if (pad_.drawing()) s = pad_.canClose() ? zone ? tr("Para cerrar: doble clic, un clic en el primer punto o Intro · Retroceso: quitar el último · Esc: cancelar") : tr("Para terminar: doble clic o Intro · Retroceso: quitar el último · Esc: cancelar") : tr("Sigue con el siguiente punto · Esc: cancelar");
    else switch (pad_.tool()) {
        case Tool::Select: s = pad_.chosen() < 0 ? tr("Clic: elegir · arrastra el fondo para moverte · rueda: acercar") : tr("Arrastra un punto para moverlo, o uno pequeño para añadir otro · Supr: borrar"); break;
        case Tool::Zone: s = tr("Haz clic en cada esquina de la zona"); break;
        case Tool::Beyond: s = tr("Marca la orilla de un lado a otro: el mar queda a la izquierda según avanzas"); break;
        case Tool::Road: s = tr("Haz clic en cada punto del recorrido"); break;
        case Tool::Crossing: s = tr("Haz clic sobre una calle"); break;
    }
    gtk_label_set_text(GTK_LABEL(hint_), s.c_str());
    gtk_widget_set_tooltip_text(hint_, s.c_str());
    gtk_widget_set_sensitive(undo_, pad_.canUndo());
    gtk_widget_set_sensitive(redo_, pad_.canRedo());
}
void TerrainPad::refreshPreview() {
    if (!start_.preview) return;
    const int w = 360 * gtk_widget_get_scale_factor(win_), h = std::clamp(int(w / start_.aspect), 40, w * 2);
    worker_->submit([make = start_.preview, land = pad_.land(), drop = dropOld(), w, h](const Worker<art::Image>::Cancelled& stale) { return make(land, drop, w, h, stale); }, [this](art::Image im) {
        if (im.width < 1) return;
        GBytes* b = g_bytes_new(im.rgb.data(), im.rgb.size());
        GdkTexture* t = gdk_memory_texture_new(im.width, im.height, GDK_MEMORY_R8G8B8, b, gsize(im.width) * 3);
        g_bytes_unref(b);
        gtk_picture_set_paintable(GTK_PICTURE(image_), GDK_PAINTABLE(t));
        g_object_unref(t);
    }, true);
}
void TerrainPad::edit(const char* k, const std::function<void(LandItem&)>& f) {
    if (building_) return;
    if (pad_.tool() != Tool::Select) { f(like_[int(pad_.tool())]); pad_.prepare(like_[int(pad_.tool())]); }
    else if (const int i = pad_.chosen(); i >= 0) pad_.change(k, [&](art::Terrain& t) { f(t.items[size_t(i)]); });
    changed(false);
}
void TerrainPad::useMaterial(const std::string& m) {
    if (pad_.tool() == Tool::Select && pad_.chosen() < 0) pad_.change("", [&](art::Terrain& t) { t.base = m; t.tinted = false; });
    else {
        const bool next = pad_.tool() != Tool::Select;
        edit("", [&](LandItem& i) {
            if (i.kind == Kind::Road && next && (i.material == "asfalto") != (m == "asfalto")) {      // un camino es más estrecho y no lleva aceras
                const bool street = m == "asfalto";
                i.width = street ? 7 : 2.5; i.walk = street ? 2 : 0; i.lines = street; i.curved = !street;
            }
            if (i.name == tr(art::landMaterial(i.material).label)) i.name = tr(art::landMaterial(m).label);      // el nombre que se puso solo
            i.material = m;
            i.tinted = false;
        });
    }
    changed(true);
}
void TerrainPad::rebuild() {
    building_ = true;
    if (!gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(tools_[int(pad_.tool())]))) gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(tools_[int(pad_.tool())]), TRUE);
    const bool drawing = pad_.tool() != Tool::Select;
    const LandItem* i = drawing ? &like_[int(pad_.tool())] : pad_.item();
    const Kind kind = pad_.tool() == Tool::Crossing ? Kind::Crossing : i ? i->kind : Kind::Zone;
    const std::string now = i ? i->material : pad_.land().base;
    gtk_label_set_text(GTK_LABEL(title_), drawing ? tr("Material para dibujar") : i ? (tr("Material de «") + i->name + "»").c_str() : tr("Material del fondo"));
    for (const auto& [k, b] : swatches_) {
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(b), k == now && !(i && i->tinted) && kind != Kind::Crossing);
        gtk_widget_set_sensitive(b, kind != Kind::Crossing);
    }
    clearBox(props_);
    const auto row = [&](const char* label, GtkWidget* w) {
        GtkWidget* r = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
        GtkWidget* l = gtk_label_new(label);
        gtk_label_set_xalign(GTK_LABEL(l), 0);
        gtk_widget_set_hexpand(l, TRUE);
        gtk_box_append(GTK_BOX(r), l);
        gtk_box_append(GTK_BOX(r), w);
        gtk_box_append(GTK_BOX(props_), r);
    };
    const auto spin = [&](const char* label, double v, double lo, double hi, double step, double LandItem::*m) {
        GtkWidget* s = gtk_spin_button_new_with_range(lo, hi, step);
        gtk_spin_button_set_digits(GTK_SPIN_BUTTON(s), 1);
        gtk_spin_button_set_value(GTK_SPIN_BUTTON(s), v);
        onChange(s, "value-changed", [this, s, m, label] { edit(label, [&](LandItem& q) { q.*m = gtk_spin_button_get_value(GTK_SPIN_BUTTON(s)); }); });
        row(label, s);
    };
    const auto check = [&](const char* label, bool v, bool LandItem::*m) {
        GtkWidget* c = gtk_check_button_new_with_label(label);
        gtk_check_button_set_active(GTK_CHECK_BUTTON(c), v);
        onChange(c, "toggled", [this, c, m] {
            if (building_) return;
            edit("", [&](LandItem& q) { q.*m = gtk_check_button_get_active(GTK_CHECK_BUTTON(c)); });
            const LandItem* q = pad_.tool() == Tool::Select ? pad_.item() : nullptr;
            if (q && q->*m != bool(gtk_check_button_get_active(GTK_CHECK_BUTTON(c)))) { building_ = true; gtk_check_button_set_active(GTK_CHECK_BUTTON(c), q->*m); building_ = false; }     // no se ha podido
        });
        gtk_box_append(GTK_BOX(props_), c);
    };
    if (i && !drawing) {
        GtkWidget* e = gtk_entry_new();
        gtk_editable_set_text(GTK_EDITABLE(e), i->name.c_str());
        gtk_entry_set_max_length(GTK_ENTRY(e), 60);
        onChange(e, "changed", [this, e] { edit("nombre", [&](LandItem& q) { q.name = gtk_editable_get_text(GTK_EDITABLE(e)); }); });
        row(tr("Nombre"), e);
    }
    if (kind != Kind::Crossing) {
        const art::Color c = i ? colorOf(*i) : pad_.land().tinted ? pad_.land().color : art::landMaterial(pad_.land().base).color;
        GtkWidget* b = gtk_color_dialog_button_new(gtk_color_dialog_new());
        gtk_color_dialog_set_with_alpha(gtk_color_dialog_button_get_dialog(GTK_COLOR_DIALOG_BUTTON(b)), FALSE);
        const GdkRGBA k{c.r / 255.f, c.g / 255.f, c.b / 255.f, 1};
        gtk_color_dialog_button_set_rgba(GTK_COLOR_DIALOG_BUTTON(b), &k);
        onNotify(b, "notify::rgba", [this, b] {
            if (building_) return;
            const GdkRGBA* q = gtk_color_dialog_button_get_rgba(GTK_COLOR_DIALOG_BUTTON(b));
            const auto u = [](float v) { return uint8_t(v * 255 + 0.5f); };
            const art::Color n{u(q->red), u(q->green), u(q->blue)};
            if (pad_.tool() == Tool::Select && pad_.chosen() < 0) { pad_.change("", [&](art::Terrain& t) { t.color = n; t.tinted = true; }); changed(false); }
            else edit("", [&](LandItem& x) { x.color = n; x.tinted = true; });
        });
        row(tr("Color"), b);
    }
    if (i && kind != Kind::Crossing) {
        check(tr("Bordes curvos"), i->curved, &LandItem::curved);
        if (kind == Kind::Road) {
            spin(tr("Ancho (m)"), i->width, 0.5, 40, 0.5, &LandItem::width);
            spin(tr("Aceras (m; 0: sin aceras)"), i->walk, 0, 15, 0.5, &LandItem::walk);
            check(tr("Raya discontinua"), i->lines, &LandItem::lines);
            check(tr("Sigue hasta el horizonte"), i->endless, &LandItem::endless);
        } else {
            spin(tr("Orilla o borde (m)"), i->edge, 0, 15, 0.1, &LandItem::edge);
            std::vector<const char*> names;
            guint at = 0;
            for (const art::LandMaterial& m : art::landMaterials()) { if (i->edgeMaterial == m.key) at = guint(names.size()); names.push_back(tr(m.label)); }
            names.push_back(nullptr);
            GtkWidget* dd = gtk_drop_down_new_from_strings(names.data());
            gtk_drop_down_set_selected(GTK_DROP_DOWN(dd), at);
            onNotify(dd, "notify::selected", [this, dd] { if (!building_) edit("", [&](LandItem& q) { q.edgeMaterial = art::landMaterials()[std::min<size_t>(gtk_drop_down_get_selected(GTK_DROP_DOWN(dd)), art::landMaterials().size() - 1)].key; }); });
            row(tr("Material de la orilla"), dd);
        }
    }
    if (i && !drawing) {
        GtkWidget* g = gtk_grid_new();
        gtk_grid_set_column_homogeneous(GTK_GRID(g), TRUE);
        gtk_grid_set_row_spacing(GTK_GRID(g), 4); gtk_grid_set_column_spacing(GTK_GRID(g), 4);
        int n = 0;
        const auto small_ = [&](const char* label, const char* tip, std::function<void()> f) {
            GtkWidget* b = gtk_button_new_with_label(label);
            gtk_widget_set_tooltip_text(b, tip);
            onChange(b, "clicked", [this, f = std::move(f)] { f(); g_idle_add_full(G_PRIORITY_DEFAULT_IDLE, [](gpointer w) -> gboolean {      // rehace estos mismos botones
                if (auto* q = static_cast<TerrainPad*>(g_object_get_data(G_OBJECT(w), "terrainpad"))) q->changed(true);
                return G_SOURCE_REMOVE;
            }, g_object_ref(win_), g_object_unref); });
            gtk_grid_attach(GTK_GRID(g), b, n % 2, n / 2, 1, 1);
            ++n;
        };
        if (kind == Kind::Zone || kind == Kind::Beyond) {
            small_(tr("Subir"), tr("Por encima de la zona siguiente"), [this] { pad_.raise(true); });
            small_(tr("Bajar"), tr("Por debajo de la zona anterior"), [this] { pad_.raise(false); });
        }
        if (kind != Kind::Crossing) small_(tr("Duplicar"), tr("Una copia al lado"), [this] { pad_.duplicate(); });
        if (kind != Kind::Crossing && pad_.point() >= 0) small_(tr("Quitar punto"), tr("El punto elegido (también con Supr)"), [this] { pad_.erasePoint(); });
        if (kind == Kind::Beyond) small_(tr("Cambiar de lado"), tr("Pone el mar al otro lado de la orilla"), [this] { pad_.change("", [&](art::Terrain& t) { auto& p = t.items[size_t(pad_.chosen())].points; std::reverse(p.begin(), p.end()); }); });
        small_(tr("Borrar"), tr("Quita este elemento del terreno"), [this] { pad_.eraseItem(); });
        gtk_box_append(GTK_BOX(props_), g);
    }
    // Lista: calles primero, porque van encima; al final, el fondo.
    clearBox(list_);
    const auto line = [&](const std::string& name, const art::Color& c, int at) {
        GtkWidget* b = gtk_toggle_button_new();
        gtk_widget_add_css_class(b, "flat");
        GtkWidget* r = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
        GtkWidget* dot = gtk_drawing_area_new();
        gtk_widget_set_size_request(dot, 16, 16);
        gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(dot), [](GtkDrawingArea*, cairo_t* cr, int, int, gpointer p) { ink(cr, *static_cast<art::Color*>(p)); cairo_paint(cr); }, new art::Color(c), [](gpointer p) { delete static_cast<art::Color*>(p); });
        gtk_widget_set_valign(dot, GTK_ALIGN_CENTER);
        GtkWidget* l = gtk_label_new(name.c_str());
        gtk_label_set_ellipsize(GTK_LABEL(l), PANGO_ELLIPSIZE_END);
        gtk_box_append(GTK_BOX(r), dot);
        gtk_box_append(GTK_BOX(r), l);
        gtk_button_set_child(GTK_BUTTON(b), r);
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(b), !drawing && pad_.chosen() == at);
        onChange(b, "toggled", [this, at] {
            if (building_) return;
            pad_.setTool(Tool::Select);
            pad_.choose(at);
            g_idle_add_full(G_PRIORITY_DEFAULT_IDLE, [](gpointer w) -> gboolean {
                if (auto* q = static_cast<TerrainPad*>(g_object_get_data(G_OBJECT(w), "terrainpad"))) q->changed(true);
                return G_SOURCE_REMOVE;
            }, g_object_ref(win_), g_object_unref);
        });
        gtk_box_append(GTK_BOX(list_), b);
    };
    const auto& items = pad_.land().items;
    for (const Kind k : {Kind::Crossing, Kind::Road, Kind::Zone})
        for (int q = int(items.size()) - 1; q >= 0; --q) {
            const LandItem& x = items[size_t(q)];
            if (x.kind == k || (k == Kind::Zone && x.kind == Kind::Beyond)) line(x.name.empty() ? tr("(sin nombre)") : x.name, k == Kind::Crossing ? art::Color{240, 240, 236} : colorOf(x), q);
        }
    line(tr("Fondo: ") + std::string(tr(art::landMaterial(pad_.land().base).label)), pad_.land().tinted ? pad_.land().color : art::landMaterial(pad_.land().base).color, -1);
    building_ = false;
}
bool TerrainPad::key(guint k, GdkModifierType m) {
    GtkWidget* f = gtk_window_get_focus(GTK_WINDOW(win_));
    if (f && GTK_IS_EDITABLE(f) && k != GDK_KEY_Escape) return false;       // se está escribiendo un nombre o un número
    const guint low = gdk_keyval_to_lower(k);
    if (m & GDK_CONTROL_MASK) {
        if (low == GDK_KEY_z && !(m & GDK_SHIFT_MASK)) pad_.undo();
        else if (low == GDK_KEY_y || low == GDK_KEY_z) pad_.redo();
        else return false;
        changed(true);
        return true;
    }
    if (m & GDK_ALT_MASK) return false;
    switch (k) {
    case GDK_KEY_Return: case GDK_KEY_KP_Enter: if (!pad_.drawing()) return false; pad_.finish(); break;
    case GDK_KEY_BackSpace: if (!pad_.back() && !pad_.erasePoint() && !pad_.eraseItem()) return false; break;
    case GDK_KEY_Delete: case GDK_KEY_KP_Delete: if (pad_.drawing() ? !pad_.back() : !pad_.erasePoint() && !pad_.eraseItem()) return false; break;
    case GDK_KEY_Escape:
        if (pad_.drawing()) pad_.cancel();
        else if (pad_.tool() != Tool::Select) pad_.setTool(Tool::Select);
        else if (pad_.chosen() >= 0) pad_.choose(-1);
        else return false;
        gtk_widget_grab_focus(area_);
        break;
    default: return false;
    }
    changed(true);
    return true;
}
// El terreno en el plano: se pinta con cairo, sin calcular las piezas, para que siga al ratón.
void TerrainPad::drawLand(cairo_t* cr, const PlanFrame& f) const {
    const art::Terrain& t = pad_.land();
    ink(cr, t.tinted ? t.color : art::landMaterial(t.base).color);
    cairo_paint(cr);
    const auto path = [&](const std::vector<Point2>& l, bool closed) {
        cairo_new_path(cr);
        for (size_t i = 0; i < l.size(); ++i) { const Point2 p = f.toScreen(l[i]); if (i) cairo_line_to(cr, p.x, p.y); else cairo_move_to(cr, p.x, p.y); }
        if (closed) cairo_close_path(cr);
    };
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    std::vector<const LandItem*> all;
    for (const LandItem& i : t.items) all.push_back(&i);
    LandItem now = pad_.draft();                                 // lo que se está dibujando, hasta donde está el ratón
    if (pad_.drawing()) { if (!pad_.closing()) now.points.push_back(pad_.mouse()); all.push_back(&now); }
    for (const LandItem* i : all) {
        if (i->kind != Kind::Zone && i->kind != Kind::Beyond) continue;
        if (i->points.size() < i->least()) continue;
        const bool half = i == &now;
        const std::vector<Point2> ring = art::landOutline(*i);
        const art::Color c = colorOf(*i);
        if (i->edge > 0 && !half) {
            LandItem shore = *i;
            shore.endless = true;                                // la del mar también sigue hasta el horizonte
            path(i->kind == Kind::Zone ? ring : art::roadLine(shore), i->kind == Kind::Zone);
            cairo_set_line_width(cr, i->edge * 2 * f.scale());
            ink(cr, art::landMaterial(i->edgeMaterial).color);
            cairo_stroke(cr);
        }
        path(ring, true);
        cairo_set_source_rgba(cr, c.r / 255.0, c.g / 255.0, c.b / 255.0, half ? 0.6 : 1);
        if (half) { cairo_fill(cr); continue; }
        cairo_fill_preserve(cr);
        ink(cr, c, 0.55);
        cairo_set_line_width(cr, 1);
        cairo_stroke(cr);
    }
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_BUTT);
    for (int pass = 0; pass < 5; ++pass)                         // aceras, bordillos, caminos, calzadas y rayas
        for (const LandItem* i : all) {
            if (i->kind != Kind::Road || i->points.size() < 2) continue;
            const bool street = i->material == "asfalto";
            if ((pass < 2 && i->walk <= 0) || (pass == 2 && street) || (pass == 3 && !street) || (pass == 4 && (!street || !i->lines))) continue;
            path(art::roadLine(*i), false);
            const double wide = pass == 0 ? i->width + 2 * i->walk : pass == 1 ? i->width + 0.32 : pass == 4 ? 0.14 : i->width;
            cairo_set_line_width(cr, std::max(wide * f.scale(), pass == 4 ? 1.0 : 1.5));
            if (pass == 0) ink(cr, art::landMaterial("losa").color); else if (pass == 1) cairo_set_source_rgb(cr, 0.88, 0.87, 0.84); else if (pass == 4) cairo_set_source_rgb(cr, 0.92, 0.92, 0.89); else ink(cr, colorOf(*i));
            const double dash[] = {2 * f.scale(), 2 * f.scale()};
            if (pass == 4) cairo_set_dash(cr, dash, 2, -f.scale());
            cairo_stroke(cr);
            cairo_set_dash(cr, nullptr, 0, 0);
        }
    for (const LandItem* i : all) {
        art::CrossingSpot q;
        if (i->kind != Kind::Crossing) continue;
        if (!art::crossingSpot(t, *i, q)) {                      // la calle ya no está: se ve dónde quedó
            const Point2 p = f.toScreen(i->points[0]);
            cairo_new_path(cr);
            cairo_arc(cr, p.x, p.y, 6, 0, 2 * G_PI);
            cairo_set_source_rgb(cr, 0.8, 0.2, 0.2); cairo_set_line_width(cr, 2); cairo_stroke(cr);
            continue;
        }
        const Point2 a = f.toScreen({q.at.x + q.along.y * q.half, q.at.y - q.along.x * q.half}), b = f.toScreen({q.at.x - q.along.y * q.half, q.at.y + q.along.x * q.half});
        const double n = std::max(2, int(q.half * 2)), dash[] = {q.half * 2 / n * 0.52 * f.scale(), q.half * 2 / n * 0.48 * f.scale()};
        cairo_new_path(cr);
        cairo_move_to(cr, a.x, a.y); cairo_line_to(cr, b.x, b.y);
        cairo_set_line_width(cr, 3 * f.scale());
        cairo_set_dash(cr, dash, 2, -dash[1] / 2);
        cairo_set_source_rgb(cr, 0.96, 0.96, 0.93);
        cairo_stroke(cr);
        cairo_set_dash(cr, nullptr, 0, 0);
    }
}
void TerrainPad::draw(cairo_t* cr, int w, int) {
    if (!framed_ && w > 40) showAll();
    PlanFrame f = frame();
    f.under = [&](cairo_t* c) { drawLand(c, f); };
    static const art::Plan none;
    drawPlan(cr, start_.scene ? *start_.scene : none, f, 0, 0, {});
    drawEye(cr, f, start_.eye, 0.03);
    const auto line = [&](const std::vector<Point2>& l, bool closed) {
        cairo_new_path(cr);
        for (size_t i = 0; i < l.size(); ++i) { const Point2 p = f.toScreen(l[i]); if (i) cairo_line_to(cr, p.x, p.y); else cairo_move_to(cr, p.x, p.y); }
        if (closed) cairo_close_path(cr);
    };
    const auto traced = [&](double width) {                      // se ve sobre cualquier color
        cairo_set_source_rgba(cr, 1, 1, 1, 0.9); cairo_set_line_width(cr, width + 2); cairo_stroke_preserve(cr);
        cairo_set_source_rgb(cr, 0.80, 0.10, 0.25); cairo_set_line_width(cr, width); cairo_stroke(cr);
    };
    const auto dot = [&](const Point2& at, double r, bool full) {
        const Point2 p = f.toScreen(at);
        cairo_new_path(cr);
        cairo_arc(cr, p.x, p.y, r, 0, 2 * G_PI);
        if (full) cairo_set_source_rgb(cr, 0.80, 0.10, 0.25); else cairo_set_source_rgb(cr, 1, 1, 1);
        cairo_fill_preserve(cr);
        if (full) cairo_set_source_rgb(cr, 1, 1, 1); else cairo_set_source_rgb(cr, 0.80, 0.10, 0.25);
        cairo_set_line_width(cr, 1.6);
        cairo_stroke(cr);
    };
    const auto text = [&](const std::string& s, double x, double y) {
        cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
        cairo_set_font_size(cr, 12);
        cairo_move_to(cr, x, y);
        cairo_text_path(cr, s.c_str());
        cairo_set_source_rgba(cr, 1, 1, 1, 0.9); cairo_set_line_width(cr, 3); cairo_stroke_preserve(cr);
        cairo_set_source_rgb(cr, 0.2, 0.2, 0.25); cairo_fill(cr);
    };
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    if (pad_.drawing()) {
        const LandItem& i = pad_.draft();
        LandItem to = i;
        if (!pad_.closing()) to.points.push_back(pad_.mouse());
        LandItem open = to;
        if (open.kind == Kind::Zone) open.kind = Kind::Road;     // sin cerrar: el recorrido hasta el ratón
        line(art::landLine(open), false);
        traced(2);
        if (i.kind == Kind::Zone && to.points.size() >= 3) {     // por dónde se cerraría
            const double dash[] = {6, 5};
            line({to.points.back(), to.points.front()}, false);
            cairo_set_dash(cr, dash, 2, 0);
            traced(1.4);
            cairo_set_dash(cr, nullptr, 0, 0);
        }
        for (size_t k = 0; k < i.points.size(); ++k) dot(i.points[k], k == 0 && pad_.closing() ? 10 : 5, k == 0);
        const Point2 a = i.points.back(), b = pad_.mouse(), m = f.toScreen(b);
        char s[32];
        std::snprintf(s, sizeof s, tr("%.1f m"), std::hypot(a.x - b.x, a.y - b.y));
        text(pad_.closing() ? tr("Clic: cerrar") : s, m.x + 14, m.y - 10);
        return;
    }
    if (const LandItem* i = pad_.item()) {
        if (i->kind != Kind::Crossing) { line(art::landLine(*i), i->kind == Kind::Zone); traced(2); }
        for (const Point2& p : pad_.middles()) dot(p, 3.8, false);
        for (size_t k = 0; k < i->points.size(); ++k) dot(i->points[k], 6, int(k) == pad_.point());
    }
}
