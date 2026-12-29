// Ventana de biblioteca: miniaturas a la izquierda, vista previa en el centro y controles a la derecha.
#include "window.hpp"
#include <algorithm>
#include <cmath>
#include "artcore/building.hpp"
#include "landedit.hpp"
#include "placepad.hpp"
#include "terrainpad.hpp"
#include "widgets.hpp"
using comic::Panel;
using comic::Section;
using art::Vec3;
struct Window::Shelf {
    Window* owner = nullptr;
    Section section = Section::People;
    std::string group;                                  // vacío: todos; "*": favoritos; "+": recientes
    std::vector<comic::ShelfItem> items;
    std::map<std::string, std::shared_ptr<const comic::Comic::Person>> people;    // "@clave": del cómic
    std::map<std::string, GtkWidget*> pictures;         // miniaturas a la vista
    std::vector<std::string> shown;                     // en el orden de la cuadrícula
    comic::ShelfNotes notes;
    std::string ref;                                    // lo que hay en la mesa
    art::Id root = 0;
    bool air = false;
    std::string wanted;                                 // lo último pedido
    bool loading = false;                               // lo elegido aún no está en la mesa
    int after = 0;                                      // al llegar: 1 insertarlo, 2 insertarlo y cerrar
    std::array<GtkWidget*, comic::kSections> tabs{};
    GtkWidget* land = nullptr;                          // «Dibujar mi terreno…», solo en Terreno
    GtkWidget *flow = nullptr, *search = nullptr, *groups = nullptr, *star = nullptr, *empty = nullptr;
    std::vector<std::string> groupKeys;
    std::unique_ptr<Worker<std::shared_ptr<comic::Bench>>> loader;
    std::unique_ptr<PlacePad> pad;                      // plano para elegir el sitio
    GtkWidget* where = nullptr;                         // interruptor que lo muestra
    struct Ground { std::shared_ptr<const art::Plan> scene; art::Plan item; comic::Spot spot; bool seek = false; };
    std::unique_ptr<Worker<std::shared_ptr<Ground>>> grounds;
    bool seek = true;                                   // lo de la mesa aún no tiene sitio
    bool padded() const { return pad && gtk_widget_get_visible(pad->widget()); }
};
static art::fs::path notesFile() { return userLibrary() / "biblioteca.json"; }

Window::Window(Window& owner, Section section) : lib_(owner.lib_), res_(owner.res_), comic_(comic::Comic::create({})) {
    shelf_ = std::make_shared<Shelf>();
    Shelf& k = *shelf_;
    k.owner = &owner;
    k.section = section;
    k.notes = comic::loadNotes(notesFile());
    k.loader = std::make_unique<Worker<std::shared_ptr<comic::Bench>>>();
    k.grounds = std::make_unique<Worker<std::shared_ptr<Shelf::Ground>>>();
    k.pad = std::make_unique<PlacePad>();
    k.pad->findSpot = [this] { refreshPad(true); };
    comic_.style = owner.comic_.style;
    building_ = true;
    win_ = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(win_), (std::string(tr("Biblioteca — ")) + kAppName).c_str());
    gtk_window_set_default_size(GTK_WINDOW(win_), 1300, 840);
    gtk_window_set_transient_for(GTK_WINDOW(win_), GTK_WINDOW(owner.win_));
    gtk_window_set_destroy_with_parent(GTK_WINDOW(win_), TRUE);
    gtk_window_set_icon_name(GTK_WINDOW(win_), kAppDir);

    GtkWidget* root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    GtkWidget* tabs = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(tabs, "linked");
    gtk_widget_set_halign(tabs, GTK_ALIGN_CENTER);
    gtk_widget_set_margin_top(tabs, 8); gtk_widget_set_margin_bottom(tabs, 8);
    for (size_t i = 0; i < comic::kSections; ++i) {
        GtkWidget* b = k.tabs[i] = gtk_toggle_button_new_with_label(comic::sectionName(Section(i)));
        if (i) gtk_toggle_button_set_group(GTK_TOGGLE_BUTTON(b), GTK_TOGGLE_BUTTON(k.tabs[0]));
        gtk_widget_set_size_request(b, 120, -1);
        onChange(b, "toggled", [this, b, i] { if (!building_ && gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(b))) showSection(Section(i)); });
        gtk_box_append(GTK_BOX(tabs), b);
    }
    gtk_box_append(GTK_BOX(root), tabs);

    GtkWidget* left = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_set_size_request(left, 396, -1);
    gtk_widget_set_margin_start(left, 8);
    GtkWidget* line = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    k.search = gtk_search_entry_new();
    gtk_search_entry_set_placeholder_text(GTK_SEARCH_ENTRY(k.search), tr("Buscar"));
    gtk_widget_set_hexpand(k.search, TRUE);
    onChange(k.search, "search-changed", [this] { if (!building_) fillShelf(); });
    onChange(k.search, "stop-search", [this] { gtk_editable_set_text(GTK_EDITABLE(shelf_->search), ""); });
    k.groups = gtk_drop_down_new(G_LIST_MODEL(gtk_string_list_new(nullptr)), nullptr);
    gtk_widget_set_size_request(k.groups, 180, -1);
    onNotify(k.groups, "notify::selected", [this] {
        const guint i = gtk_drop_down_get_selected(GTK_DROP_DOWN(shelf_->groups));
        if (building_ || i >= shelf_->groupKeys.size()) return;
        shelf_->group = shelf_->groupKeys[i];
        fillShelf();
    });
    gtk_box_append(GTK_BOX(line), k.search);
    gtk_box_append(GTK_BOX(line), k.groups);
    gtk_box_append(GTK_BOX(left), line);
    k.flow = gtk_flow_box_new();
    gtk_flow_box_set_homogeneous(GTK_FLOW_BOX(k.flow), TRUE);
    gtk_flow_box_set_min_children_per_line(GTK_FLOW_BOX(k.flow), 3);
    gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(k.flow), 8);
    gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(k.flow), GTK_SELECTION_SINGLE);
    gtk_widget_set_valign(k.flow, GTK_ALIGN_START);
    // Un clic lo enseña; dos, lo ponen en la escena.
    g_signal_connect(k.flow, "selected-children-changed", G_CALLBACK(+[](GtkFlowBox* f, gpointer p) {
        auto* w = static_cast<Window*>(p);
        if (w->building_) return;
        GList* l = gtk_flow_box_get_selected_children(f);
        const int i = l ? gtk_flow_box_child_get_index(GTK_FLOW_BOX_CHILD(l->data)) : -1;
        g_list_free(l);
        if (i >= 0 && size_t(i) < w->shelf_->shown.size() && w->shelf_->shown[size_t(i)] != (w->shelf_->loading ? w->shelf_->wanted : w->shelf_->ref)) w->pickItem(w->shelf_->shown[size_t(i)]);
    }), this);
    k.land = gtk_button_new_with_label(tr("Dibujar mi terreno…"));
    gtk_widget_set_tooltip_text(k.land, tr("Abre el editor sobre la escena: césped, calles, agua, piedra…"));
    onChange(k.land, "clicked", [this] { guarded([&] { if (shelf_->owner) shelf_->owner->openTerrain(); }); });
    gtk_box_append(GTK_BOX(left), k.land);
    k.empty = gtk_label_new("");
    gtk_label_set_wrap(GTK_LABEL(k.empty), TRUE);
    gtk_widget_set_margin_top(k.empty, 6);
    gtk_box_append(GTK_BOX(left), k.empty);
    GtkWidget* sc = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sc), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(sc), k.flow);
    gtk_widget_set_vexpand(sc, TRUE);
    gtk_box_append(GTK_BOX(left), sc);

    GtkWidget* hidden = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);        // planos y páginas: aquí no se usan
    buildViews(hidden);
    gtk_widget_set_visible(hidden, FALSE);
    GtkWidget* outer = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
    GtkWidget* inner = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_paned_set_start_child(GTK_PANED(outer), left);
    gtk_paned_set_resize_start_child(GTK_PANED(outer), FALSE);
    gtk_paned_set_shrink_start_child(GTK_PANED(outer), FALSE);
    gtk_paned_set_end_child(GTK_PANED(outer), inner);
    gtk_widget_set_size_request(view_[Main].area, 260, 220);
    GtkWidget* middle = gtk_paned_new(GTK_ORIENTATION_VERTICAL);
    gtk_paned_set_start_child(GTK_PANED(middle), view_[Main].area);
    gtk_paned_set_shrink_start_child(GTK_PANED(middle), FALSE);
    gtk_paned_set_end_child(GTK_PANED(middle), k.pad->widget());
    gtk_paned_set_shrink_end_child(GTK_PANED(middle), FALSE);
    gtk_paned_set_position(GTK_PANED(middle), 330);
    gtk_paned_set_start_child(GTK_PANED(inner), middle);
    gtk_paned_set_shrink_start_child(GTK_PANED(inner), FALSE);
    gtk_paned_set_end_child(GTK_PANED(inner), propertyColumn());
    gtk_paned_set_resize_end_child(GTK_PANED(inner), FALSE);
    gtk_paned_set_shrink_end_child(GTK_PANED(inner), FALSE);
    gtk_widget_set_vexpand(outer, TRUE);
    gtk_box_append(GTK_BOX(root), outer);
    gtk_box_append(GTK_BOX(root), hidden);

    GtkWidget* foot = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    for (const auto side : {gtk_widget_set_margin_start, gtk_widget_set_margin_end, gtk_widget_set_margin_top, gtk_widget_set_margin_bottom}) side(foot, 8);
    k.star = gtk_toggle_button_new_with_label(tr("★ Favorito"));
    onChange(k.star, "toggled", [this] {
        if (building_ || shelf_->ref.empty() || shelf_->people.count(shelf_->ref)) return;
        guarded([&] {
            shelf_->notes.toggle(shelf_->ref);
            comic::saveNotes(shelf_->notes, notesFile());
            fillShelf();
        });
    });
    k.where = gtk_toggle_button_new_with_label(tr("Elegir el sitio"));
    gtk_widget_set_tooltip_text(k.where, tr("Muestra la escena desde arriba para decidir dónde se pone"));
    onChange(k.where, "toggled", [this] {
        gtk_widget_set_visible(shelf_->pad->widget(), gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(shelf_->where)));
        if (shelf_->padded()) refreshPad(shelf_->seek);
    });
    gtk_widget_set_visible(k.pad->widget(), FALSE);
    status_ = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(status_), 0);
    gtk_label_set_ellipsize(GTK_LABEL(status_), PANGO_ELLIPSIZE_END);
    gtk_widget_set_hexpand(status_, TRUE);
    GtkWidget* add = gtk_button_new_with_label(tr("Insertar"));
    gtk_widget_set_tooltip_text(add, tr("Lo pone en la escena y deja la biblioteca abierta para añadir más"));
    GtkWidget* last = gtk_button_new_with_label(tr("Insertar y cerrar"));
    gtk_widget_add_css_class(last, "suggested-action");
    onChange(add, "clicked", [this] { guarded([&] { insertItem(false); }); });
    onChange(last, "clicked", [this] { guarded([&] { insertItem(true); }); });
    for (GtkWidget* w : {k.star, k.where, status_, add, last}) gtk_box_append(GTK_BOX(foot), w);
    gtk_box_append(GTK_BOX(root), foot);
    gtk_window_set_child(GTK_WINDOW(win_), root);

    for (const auto& [name, back] : {std::pair{"undo", true}, std::pair{"redo", false}}) {      // Ctrl+Z también aquí
        GtkEventController* c = gtk_shortcut_controller_new();
        using C = std::pair<Window*, bool>;
        gtk_shortcut_controller_add_shortcut(GTK_SHORTCUT_CONTROLLER(c), gtk_shortcut_new(gtk_shortcut_trigger_parse_string(back ? "<Control>z" : "<Control><Shift>z"),
            gtk_callback_action_new([](GtkWidget*, GVariant*, gpointer p) -> gboolean {
                const auto* q = static_cast<C*>(p);
                Window* w = q->first;
                if (q->second ? w->history_.undo(w->comic_) : w->history_.redo(w->comic_)) { w->lastEdit_.clear(); w->reload(); }
                return TRUE;
            }, new C{this, back}, [](gpointer p) { delete static_cast<C*>(p); })));
        gtk_widget_add_controller(win_, c);
        (void)name;
    }
    GtkEventController* keys = gtk_event_controller_key_new();
    g_signal_connect(keys, "key-pressed", G_CALLBACK(+[](GtkEventControllerKey*, guint q, guint, GdkModifierType m, gpointer p) -> gboolean {
        return !(m & (GDK_CONTROL_MASK | GDK_ALT_MASK)) && static_cast<Window*>(p)->key(q);
    }), this);
    gtk_widget_add_controller(win_, keys);
    g_signal_connect(win_, "close-request", G_CALLBACK(+[](GtkWindow*, gpointer p) -> gboolean { static_cast<Window*>(p)->releaseFocus(); return FALSE; }), this);
    g_object_set_data_full(G_OBJECT(win_), "window", this, [](gpointer p) { delete static_cast<Window*>(p); });
    onNotify(win_, "notify::is-active", [this] { if (gtk_window_is_active(GTK_WINDOW(win_))) refreshPad(false); });     // la escena puede haber cambiado
    worker_ = std::make_unique<Worker<art::Image>>();
    owner.shelfWindow_ = this;
    if (!owner.thumbs_) owner.thumbs_ = std::make_unique<Thumbs>(lib_);
    owner.thumbs_->setStyle(comic_.style);
    owner.thumbs_->ready = [this](const std::string& ref, GdkTexture* t) {
        const auto at = shelf_->pictures.find(ref);
        if (at != shelf_->pictures.end()) gtk_picture_set_paintable(GTK_PICTURE(at->second), GDK_PAINTABLE(t));
    };
    building_ = false;
    readShelf();
    showSection(section);
}
// La ventana principal se va, o se cierra la biblioteca: que ninguna recuerde a la otra.
void Window::closeShelf() {
    if (shelf_ && shelf_->owner) {
        shelf_->owner->shelfWindow_ = nullptr;
        if (shelf_->owner->thumbs_) { shelf_->owner->thumbs_->ready = nullptr; shelf_->owner->thumbs_->want({}); }
    }
    if (shelfWindow_) shelfWindow_->shelf_->owner = nullptr;
    shelfWindow_ = nullptr;
    if (shelf_) { shelf_->loader.reset(); shelf_->grounds.reset(); }
}
void Window::openShelf(Section s) {
    if (!panel()) throw std::runtime_error(tr("selecciona antes el panel donde insertarlo"));
    lastSection_ = s;
    if (!shelfWindow_) new Window(*this, s);                              // se borra con su ventana
    else { shelfWindow_->readShelf(); shelfWindow_->showSection(s); }
    gtk_window_present(GTK_WINDOW(shelfWindow_->win_));
}
void Window::shelfButtons() {
    heading(tr("Añadir a la escena"));
    GtkWidget* g = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(g), 6);
    gtk_grid_set_column_spacing(GTK_GRID(g), 6);
    gtk_grid_set_column_homogeneous(GTK_GRID(g), TRUE);
    for (size_t i = 0; i < comic::kSections; ++i) {
        GtkWidget* b = gtk_button_new_with_label((std::string(comic::sectionName(Section(i))) + "…").c_str());
        gtk_widget_set_hexpand(b, TRUE);
        onChange(b, "clicked", [this, i] { guarded([&] { openShelf(Section(i)); }); });
        gtk_grid_attach(GTK_GRID(g), b, int(i % 2), int(i / 2), 1, 1);
    }
    gtk_box_append(GTK_BOX(props_), g);
}
void Window::libraryChanged(const std::string& category) {
    catalog_.erase(category);
    Window* other = shelf_ ? shelf_->owner : shelfWindow_;
    if (other) other->catalog_.erase(category);
    if (category != "characters" && category != "objects") return;
    if (Window* w = shelf_ ? this : shelfWindow_) { w->readShelf(); w->fillShelf(); }
}
void Window::readShelf() {
    Shelf& k = *shelf_;
    k.items = comic::shelfItems(lib_);
    k.people.clear();
    if (!k.owner) return;
    std::vector<comic::ShelfItem> mine;
    for (const comic::Comic::Person& p : k.owner->comic_.people()) {
        const std::string ref = "@" + p.key;
        k.people[ref] = std::make_shared<const comic::Comic::Person>(p);
        k.owner->thumbs_->forget(ref);                                    // su aspecto puede haber cambiado
        mine.push_back({ref, p.name, "Del cómic", Section::People, false});
    }
    k.items.insert(k.items.begin(), mine.begin(), mine.end());
}
void Window::showSection(Section s) {
    Shelf& k = *shelf_;
    if (k.section != s) { k.group.clear(); }
    k.section = s;
    if (k.owner) k.owner->lastSection_ = s;
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(k.where), s == Section::Structures);      // las casas, siempre sobre el plano
    gtk_widget_set_visible(k.land, s == Section::Ground);
    building_ = true;
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(k.tabs[size_t(s)]), TRUE);
    gtk_editable_set_text(GTK_EDITABLE(k.search), "");
    k.groupKeys = {"", "*", "+"};
    std::vector<const char*> names{tr("Todos"), tr("★ Favoritos"), tr("Recientes")};
    for (const comic::ShelfItem& i : k.items)
        if (i.section == s && std::find(k.groupKeys.begin(), k.groupKeys.end(), i.group) == k.groupKeys.end()) k.groupKeys.push_back(i.group);
    for (size_t i = 3; i < k.groupKeys.size(); ++i) names.push_back(tr(k.groupKeys[i].c_str()));
    names.push_back(nullptr);
    GtkStringList* l = gtk_string_list_new(names.data());
    gtk_drop_down_set_model(GTK_DROP_DOWN(k.groups), G_LIST_MODEL(l));
    g_object_unref(l);
    const auto at = std::find(k.groupKeys.begin(), k.groupKeys.end(), k.group);
    if (at == k.groupKeys.end()) k.group.clear();
    gtk_drop_down_set_selected(GTK_DROP_DOWN(k.groups), at == k.groupKeys.end() ? 0 : guint(at - k.groupKeys.begin()));
    building_ = false;
    fillShelf();
}
void Window::fillShelf() {
    Shelf& k = *shelf_;
    if (!k.owner) return;
    const std::string wanted = gtk_editable_get_text(GTK_EDITABLE(k.search));
    std::vector<const comic::ShelfItem*> list;
    const auto take = [&](bool everywhere) {
        for (const comic::ShelfItem& i : k.items) {
            if (!everywhere && i.section != k.section) continue;
            if (!everywhere && ((k.group == "*" && !k.notes.favorite(i.ref)) || (k.group == "+" && std::find(k.notes.recent.begin(), k.notes.recent.end(), i.ref) == k.notes.recent.end()) || (!k.group.empty() && k.group != "*" && k.group != "+" && i.group != k.group))) continue;
            if (comic::matches(i, wanted)) list.push_back(&i);
        }
    };
    take(false);
    const bool wide = list.empty() && !wanted.empty();
    if (wide) take(true);                                                 // no está aquí: se busca en toda la biblioteca
    if (k.group == "+" && !wide) {
        const auto place = [&](const comic::ShelfItem* i) { return std::find(k.notes.recent.begin(), k.notes.recent.end(), i->ref); };
        std::stable_sort(list.begin(), list.end(), [&](const auto* a, const auto* b) { return place(a) < place(b); });
    }
    gtk_label_set_text(GTK_LABEL(k.empty), !list.empty() ? tr("En otras secciones:") : !wanted.empty() ? tr("No hay nada con ese nombre") : k.group == "*" ? tr("Aún no hay favoritos aquí: elige algo y pulsa «★ Favorito»") : k.group == "+" ? tr("Aquí saldrá lo último que insertes") : tr("Aquí no hay nada"));
    gtk_widget_set_visible(k.empty, list.empty() || wide);
    building_ = true;
    gtk_flow_box_remove_all(GTK_FLOW_BOX(k.flow));
    k.pictures.clear();
    k.shown.clear();
    std::vector<Thumbs::Job> jobs;
    for (const comic::ShelfItem* i : list) {
        GtkWidget* b = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
        GtkWidget* pic = gtk_picture_new();
        gtk_widget_set_size_request(pic, 108, 108);
        gtk_picture_set_can_shrink(GTK_PICTURE(pic), TRUE);
        if (GdkTexture* t = k.owner->thumbs_->find(i->ref)) gtk_picture_set_paintable(GTK_PICTURE(pic), GDK_PAINTABLE(t));
        GtkWidget* l = gtk_label_new(((k.notes.favorite(i->ref) ? "★ " : "") + i->name + (k.people.count(i->ref) ? tr(" (del cómic)") : "")).c_str());
        gtk_label_set_wrap(GTK_LABEL(l), TRUE);
        gtk_label_set_lines(GTK_LABEL(l), 2);
        gtk_label_set_ellipsize(GTK_LABEL(l), PANGO_ELLIPSIZE_END);
        gtk_label_set_justify(GTK_LABEL(l), GTK_JUSTIFY_CENTER);
        gtk_label_set_max_width_chars(GTK_LABEL(l), 13);
        gtk_widget_add_css_class(l, "caption");
        gtk_box_append(GTK_BOX(b), pic);
        gtk_box_append(GTK_BOX(b), l);
        gtk_widget_set_tooltip_text(b, (i->name + " · " + tr(i->group)).c_str());
        GtkGesture* twice = gtk_gesture_click_new();
        g_signal_connect(twice, "pressed", G_CALLBACK(+[](GtkGestureClick*, int n, double, double, gpointer p) {
            // Aplazado: insertar rehace esta misma cuadrícula.
            if (n != 2) return;
            g_idle_add_full(G_PRIORITY_DEFAULT_IDLE, [](gpointer q) -> gboolean {
                if (auto* w = static_cast<Window*>(g_object_get_data(G_OBJECT(q), "window"))) w->guarded([&] { w->insertItem(false); });
                return G_SOURCE_REMOVE;
            }, g_object_ref(static_cast<Window*>(p)->win_), g_object_unref);
        }), this);
        gtk_widget_add_controller(b, GTK_EVENT_CONTROLLER(twice));
        gtk_flow_box_append(GTK_FLOW_BOX(k.flow), b);
        if (i->ref == (k.loading ? k.wanted : k.ref)) gtk_flow_box_select_child(GTK_FLOW_BOX(k.flow), gtk_flow_box_get_child_at_index(GTK_FLOW_BOX(k.flow), int(k.shown.size())));
        k.pictures[i->ref] = pic;
        k.shown.push_back(i->ref);
        const auto who = k.people.find(i->ref);
        jobs.push_back({i->ref, who == k.people.end() ? nullptr : who->second});
    }
    // Después, lo del resto de la sección: así ya estará hecho al quitar el filtro.
    for (const comic::ShelfItem& i : k.items)
        if (i.section == k.section && !k.pictures.count(i.ref) && !k.people.count(i.ref)) jobs.push_back({i.ref, nullptr});
    k.owner->thumbs_->want(std::move(jobs));
    building_ = false;
    // Lo que se ve en grande es siempre algo de la lista: si ya no está, lo primero.
    if (!k.shown.empty() && !k.pictures.count(k.loading ? k.wanted : k.ref)) gtk_flow_box_select_child(GTK_FLOW_BOX(k.flow), gtk_flow_box_get_child_at_index(GTK_FLOW_BOX(k.flow), 0));
}
void Window::pickItem(const std::string& ref) {
    Shelf& k = *shelf_;
    message(tr("Preparando…"));
    k.loading = true;
    k.wanted = ref;
    k.seek = true;
    k.pad->clear();
    k.after = 0;
    const auto who = k.people.find(ref);
    const auto person = who == k.people.end() ? nullptr : who->second;
    const double w = gtk_widget_get_width(view_[Main].area), h = gtk_widget_get_height(view_[Main].area);
    const double aspect = w > 40 && h > 40 ? w / h : 1;
    k.loader->submit([lib = lib_, ref, person, style = comic_.style, aspect](const auto&) {
        return std::make_shared<comic::Bench>(person ? comic::makeBench(*person, style, aspect) : comic::makeBench(lib, ref, style, aspect));
    }, [this, ref](std::shared_ptr<comic::Bench> b) {
        Shelf& q = *shelf_;
        if (ref != q.wanted) return;                                      // ya se ha elegido otra cosa
        comic_ = std::move(b->comic);
        q.root = node_ = b->root;
        q.ref = ref;
        q.air = false;
        try { if (!q.people.count(ref)) q.air = lib_.load(ref).boolean("air", false); } catch (const std::exception&) {}
        history_.clear();
        lastEdit_.clear();
        page_ = 1;
        panel_ = 0;
        inScene_ = true;
        ++epoch_;
        building_ = true;
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(q.star), q.notes.favorite(ref));
        gtk_widget_set_sensitive(q.star, !q.people.count(ref));
        if (isLand(q.root)) gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(q.where), FALSE);
        gtk_widget_set_sensitive(q.where, !isLand(q.root));               // va siempre en el centro
        building_ = false;
        reload();
        message(tr("Arrastra para girar · rueda: acercar · cámbialo a la derecha antes de insertarlo"));
        q.loading = false;
        if (const int then = std::exchange(q.after, 0)) guarded([&] { insertItem(then == 2); });
    }, false);
}
void Window::fitBench() {
    if (!panel() || !inScene_) return;
    refreshPad(shelf_->seek);
    const double w = gtk_widget_get_width(view_[Main].area), h = gtk_widget_get_height(view_[Main].area);
    if (w < 40 || h < 40) return;
    const comic::Rect b = panel()->box();
    if (std::fabs(b.w / b.h - w / h) < 0.004) return;
    panel()->setBox({0, 0, 110 * w / h, 110});
    if (!history_.canUndo()) comic::frameItem(look(), shelf_->root, *panel());      // nadie ha movido la cámara
}
void Window::shelfProperties() {
    Shelf& k = *shelf_;
    if (!inScene_ || !panel() || panel()->blank() || !look().find(k.root)) return;
    if (!look().find(node_)) node_ = k.root;
    GtkWidget* name = gtk_entry_new();
    gtk_editable_set_text(GTK_EDITABLE(name), look().find(k.root)->name.c_str());
    onChange(name, "changed", [this, name] {
        if (building_) return;
        guarded([&] { edit("nombre", [&] { if (art::Node* n = scene().find(shelf_->root)) n->name = gtk_editable_get_text(GTK_EDITABLE(name)); }); });
    });
    row(tr("Nombre"), name);
    GtkWidget* two = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_box_set_homogeneous(GTK_BOX(two), TRUE);
    GtkWidget* fit = gtk_button_new_with_label(tr("Encuadrar"));
    onChange(fit, "clicked", [this] { guarded([&] { edit("", [&] { comic::frameItem(look(), shelf_->root, *panel()); }); refresh(false); }); });
    GtkWidget* again = gtk_button_new_with_label(tr("Volver al original"));
    onChange(again, "clicked", [this] { pickItem(std::string(shelf_->ref)); });
    gtk_box_append(GTK_BOX(two), fit);
    gtk_box_append(GTK_BOX(two), again);
    gtk_box_append(GTK_BOX(props_), two);
    const art::Node* n = look().find(k.root);
    if (!n->body && !(n->building && (n->building->kind == "habitacion" || n->building->kind == "terreno")))
        spin(tr("Tamaño (%)"), n->size * 100, 1, 10000, 5, 0, [this](double v) { scene().resize(shelf_->root, v / 100); });
    bodyControls();
    creatureControls();
    buildingControls();
    objectControls();
    poseControls();
}
// Colores de un objeto corriente: cada uno cambia todas las piezas que lo llevan.
void Window::objectControls() {
    const art::Id unit = scene().unitOf(node_);
    const art::Node* n = look().find(unit);
    if (!n || n->body || n->creature || n->building) return;
    if (!shelf_ && node_ != unit) return;                                 // con una pieza elegida ya está su color
    const std::vector<art::Color> all = comic::objectColors(look(), unit);
    if (all.empty()) return;
    section(tr("Colores del objeto"), [&] {
        for (size_t i = 0; i < all.size() && i < 10; ++i) {
            const auto now = std::make_shared<art::Color>(all[i]);
            color((tr("Color ") + std::to_string(i + 1)).c_str(), all[i], [this, unit, now](art::Color c) { comic::recolor(scene(), unit, *now, c); *now = c; });
        }
    });
}
// Plano de la escena y del elemento, en otro hilo. Con seek, además le busca sitio.
void Window::refreshPad(bool seek) {
    Shelf& k = *shelf_;
    if (!k.padded() || !k.owner || !k.grounds || !inScene_ || !look().find(k.root)) return;
    Window& o = *k.owner;
    const Panel* view = o.panel();
    if (!view) return;
    auto snap = std::make_shared<comic::Comic>();                           // solo su escena: copiarla es inmediato
    Panel there = *view;
    PlacePad::Eye eye;
    if (!view->blank()) {
        snap->project.scenes.push_back(o.comic_.project.scenes[view->scene]);
        const comic::Rect b = view->box();
        const Vec3 p = view->camera.pose.pos, t = view->target;
        eye = {!view->camera.ortho, {p.x, p.y}, {t.x, t.y}, std::atan(std::tan(view->camera.fovY / 2) * b.w / std::max(b.h, 1e-6))};
    } else { snap->project.scenes.emplace_back(); there.target = {}; }
    const bool frame = seek || k.seek;
    k.grounds->submit([snap, there, item = look(), root = k.root, air = k.air, frame](const auto&) {
        auto g = std::make_shared<Shelf::Ground>();
        g->scene = std::make_shared<const art::Plan>(art::planOf(snap->project.scenes[0]));
        g->item = comic::itemPlan(item, root);
        if (frame) g->spot = comic::freeSpot(*snap, 0, there, item, root, air);
        g->seek = frame;
        return g;
    }, [this, eye, ref = k.ref](std::shared_ptr<Shelf::Ground> g) {
        Shelf& q = *shelf_;
        if (q.loading || q.ref != ref) return;
        q.pad->setScene(g->scene, eye);
        q.pad->setItem(std::move(g->item));
        if (g->seek) { q.pad->setSpot(g->spot, true); q.seek = false; }
    }, true);
}
void Window::insertItem(bool close) {
    Shelf& k = *shelf_;
    if (k.loading) { k.after = close ? 2 : 1; return; }
    if (!k.owner || !inScene_ || !panel() || !look().find(k.root)) return;
    Window& o = *k.owner;
    if (!o.panel()) throw std::runtime_error(tr("selecciona antes, en la página, el panel donde insertarlo"));
    const std::string name = look().find(k.root)->name;
    if (o.panel()->blank()) o.startScene(0, 0);
    if (!o.inScene_) o.enterScene();
    const bool chosen = k.padded() && k.pad->ready() && !k.seek;
    const std::string bad = chosen ? k.pad->warning() : "";
    const bool swaps = isLand(k.root) && (comic::terrainOf(o.look()) || !comic::oldGrounds(o.look()).empty());
    o.edit("", [&] {
        o.node_ = comic::adopt(o.comic_, o.panel()->scene, *o.panel(), look(), k.root, k.air, chosen ? &k.pad->spot() : nullptr);
        comic::frameRoom(o.look(), o.node_, *o.panel());
    });
    const std::string placed = o.look().find(o.node_)->name;
    o.reload();
    o.message(tr("Arrástralo en las vistas de la derecha, o pulsa «Unir con un clic» para ponerlo sobre una pieza"));
    if (!k.people.count(k.ref)) { k.notes.used(k.ref); comic::saveNotes(k.notes, notesFile()); }
    if (close) { gtk_window_close(GTK_WINDOW(win_)); return; }
    readShelf();
    if (k.group == "+" || k.section == Section::People) fillShelf();
    message((placed == name ? tr("Añadido a la escena: ") + name : tr("Añadido como personaje nuevo: ") + placed) + (bad.empty() ? "" : " · " + bad) + (swaps ? tr(" · sustituye al suelo que había") : ""));
    k.seek = true;
    refreshPad(true);                                                     // el siguiente, en otro hueco
}
// Se edita una copia; la escena solo cambia al aplicar.
void Window::openTerrain() {
    if (!panel()) throw std::runtime_error(tr("selecciona antes el panel de la escena"));
    if (panel()->blank()) startScene(0, 0);
    if (!inScene_) enterScene();
    if (!panel() || panel()->blank()) return;
    TerrainPad::Start s;
    s.parent = GTK_WINDOW(shelfWindow_ && gtk_window_is_active(GTK_WINDOW(shelfWindow_->win_)) ? shelfWindow_->win_ : win_);
    const art::Scene all = look();
    const art::Node* now = all.find(comic::terrainOf(all));
    s.fresh = !now;
    if (now && now->building->land) s.land = *now->building->land;
    for (const art::Id g : comic::oldGrounds(all)) s.old.push_back(all.find(g)->name);
    const Panel view = *panel();
    const comic::Rect b = view.box();
    s.aspect = b.w / std::max(b.h, 1e-6);
    s.scene = std::make_shared<const art::Plan>(art::planOf(all));
    const Vec3 p = view.camera.pose.pos, t = view.target;
    if (!shelf_) s.eye = {!view.camera.ortho, {p.x, p.y}, {t.x, t.y}, std::atan(std::tan(view.camera.fovY / 2) * s.aspect)};
    const std::string look_ = view.style.empty() ? comic_.style : view.style;
    const auto st = res_.styles.find(look_);
    const art::Style style = st == res_.styles.end() ? art::Style{} : st->second;
    s.preview = [all, camera = view.camera, style, height = b.h](const art::Terrain& land, bool drop, int w, int h, const std::function<bool()>& stale) -> std::optional<art::Image> {
        art::Scene q = all;
        comic::applyTerrain(q, land, drop);
        art::RenderSettings rs;
        rs.width = w; rs.height = h;
        rs.samples = 2;
        rs.dpi = h / std::max(height, 1.0) * 25.4;
        rs.cancelled = stale;
        return art::render(q, camera, style, rs);
    };
    // Aunque la ventana es modal, el panel podría haber cambiado: se guarda cuál era.
    s.apply = [this, where = view.scene](const art::Terrain& land, bool drop) {
        if (!panel() || panel()->blank() || panel()->scene != where) throw std::runtime_error(tr("La escena de ese panel ya no es la misma"));
        edit("", [&] { node_ = comic::applyTerrain(scene(), land, drop); });
        reload();
        message(tr("Terreno puesto en la escena"));
        if (shelfWindow_) shelfWindow_->refreshPad(false);
    };
    TerrainPad::open(std::move(s));
}
