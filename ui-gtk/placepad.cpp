#include "placepad.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include "widgets.hpp"
using art::Point2;
PlacePad::PlacePad() {
    box_ = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    GtkWidget* top = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_set_margin_start(top, 8); gtk_widget_set_margin_end(top, 8); gtk_widget_set_margin_top(top, 6);
    GtkWidget* title = gtk_label_new(tr("Dónde va"));
    gtk_widget_add_css_class(title, "heading");
    state_ = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(state_), 0);
    gtk_label_set_ellipsize(GTK_LABEL(state_), PANGO_ELLIPSIZE_END);
    gtk_widget_set_hexpand(state_, TRUE);
    gtk_box_append(GTK_BOX(top), title);
    gtk_box_append(GTK_BOX(top), state_);
    gtk_box_append(GTK_BOX(box_), top);
    GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_set_margin_start(row, 8); gtk_widget_set_margin_end(row, 8);
    const char* names[] = {"X", "Y", tr("Giro")};
    for (int i = 0; i < 3; ++i) {
        gtk_box_append(GTK_BOX(row), gtk_label_new(names[i]));
        spin_[i] = gtk_spin_button_new_with_range(i < 2 ? -5000 : -360, i < 2 ? 5000 : 360, i < 2 ? 0.25 : 5);
        gtk_spin_button_set_digits(GTK_SPIN_BUTTON(spin_[i]), i < 2 ? 2 : 0);
        gtk_editable_set_width_chars(GTK_EDITABLE(spin_[i]), i < 2 ? 5 : 4);
        gtk_editable_set_max_width_chars(GTK_EDITABLE(spin_[i]), i < 2 ? 5 : 4);
        gtk_widget_set_hexpand(spin_[i], TRUE);
        onChange(spin_[i], "value-changed", [this] { if (!busy_) spun(); });
        gtk_box_append(GTK_BOX(row), spin_[i]);
    }
    gtk_box_append(GTK_BOX(box_), row);
    area_ = gtk_drawing_area_new();
    gtk_widget_set_hexpand(area_, TRUE); gtk_widget_set_vexpand(area_, TRUE);
    gtk_widget_set_size_request(area_, 260, 200);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(area_), [](GtkDrawingArea*, cairo_t* cr, int w, int h, gpointer p) { static_cast<PlacePad*>(p)->draw(cr, w, h); }, this, nullptr);
    gtk_box_append(GTK_BOX(box_), area_);
    GtkWidget* low = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_box_set_homogeneous(GTK_BOX(low), TRUE);
    gtk_widget_set_margin_start(low, 8); gtk_widget_set_margin_end(low, 8);
    const auto button = [&](const char* label, const char* tip, std::function<void()> f) {
        GtkWidget* b = gtk_button_new_with_label(label);
        gtk_widget_set_tooltip_text(b, tip);
        onChange(b, "clicked", std::move(f));
        gtk_box_append(GTK_BOX(low), b);
    };
    button(tr("Girar 90°"), tr("Un cuarto de vuelta"), [this] { if (ready()) setSpot({spot_.at, std::remainder(spot_.turn + 90, 360)}, false); });
    button(tr("Buscar hueco"), tr("Lo lleva a un sitio libre delante de la cámara"), [this] { if (ready() && findSpot) findSpot(); });
    button(tr("Ver todo"), tr("Encuadra la escena entera"), [this] { showAll(); });
    gtk_box_append(GTK_BOX(box_), low);
    GtkGesture* d = gtk_gesture_drag_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(d), 0);
    g_signal_connect(d, "drag-begin", G_CALLBACK((+[](GtkGestureDrag* g, double x, double y, gpointer p) {
        auto* q = static_cast<PlacePad*>(p);
        q->startX_ = x; q->startY_ = y;
        q->startSpot_ = q->spot_.at; q->startCenter_ = q->center_;
        const PlanFrame f = q->frame();
        q->moving_ = gtk_gesture_single_get_current_button(GTK_GESTURE_SINGLE(g)) == 1 && q->placed_.pick(art::PlanSide::Top, f.toPlan(x, y), 6 / f.scale()) != 0;
    })), this);
    g_signal_connect(d, "drag-update", G_CALLBACK((+[](GtkGestureDrag*, double dx, double dy, gpointer p) {
        auto* q = static_cast<PlacePad*>(p);
        const double k = 1 / q->frame().scale();
        if (q->moving_) q->setSpot({{std::round((q->startSpot_.x + dx * k) * 100) / 100, std::round((q->startSpot_.y - dy * k) * 100) / 100}, q->spot_.turn}, false);
        else { q->center_ = {q->startCenter_.x - dx * k, q->startCenter_.y + dy * k}; gtk_widget_queue_draw(q->area_); }
    })), this);
    gtk_widget_add_controller(area_, GTK_EVENT_CONTROLLER(d));
    GtkEventController* m = gtk_event_controller_motion_new();
    g_signal_connect(m, "motion", G_CALLBACK((+[](GtkEventControllerMotion*, double x, double y, gpointer p) { auto* q = static_cast<PlacePad*>(p); q->mouseX_ = x; q->mouseY_ = y; })), this);
    gtk_widget_add_controller(area_, m);
    GtkEventController* s = gtk_event_controller_scroll_new(GTK_EVENT_CONTROLLER_SCROLL_VERTICAL);
    g_signal_connect(s, "scroll", G_CALLBACK((+[](GtkEventControllerScroll*, double, double dy, gpointer p) -> gboolean {
        auto* q = static_cast<PlacePad*>(p);
        const Point2 at = q->frame().toPlan(q->mouseX_, q->mouseY_);     // lo que hay bajo el ratón no se mueve
        const double was = q->metres_;
        q->metres_ = std::clamp(was * std::pow(1.12, dy), 1.0, 2000.0);
        const double k = q->metres_ / was;
        q->center_ = {at.x + (q->center_.x - at.x) * k, at.y + (q->center_.y - at.y) * k};
        gtk_widget_queue_draw(q->area_);
        return TRUE;
    })), this);
    gtk_widget_add_controller(area_, s);
}
PlanFrame PlacePad::frame() const {
    PlanFrame f;
    f.w = std::max(1, gtk_widget_get_width(area_)); f.h = std::max(1, gtk_widget_get_height(area_));
    f.center = center_;
    f.metres = metres_;
    return f;
}
void PlacePad::setScene(std::shared_ptr<const art::Plan> scene, const Eye& eye) { scene_ = std::move(scene); eye_ = eye; check(); }
void PlacePad::setItem(art::Plan item) { item_ = std::move(item); check(); }
void PlacePad::clear() { item_ = {}; check(); }
void PlacePad::setSpot(const comic::Spot& s, bool frame) {
    spot_ = s;
    check();
    if (frame) showAll();
}
void PlacePad::spun() {
    const auto v = [&](int i) { return gtk_spin_button_get_value(GTK_SPIN_BUTTON(spin_[i])); };
    setSpot({{v(0), v(1)}, v(2)}, false);
}
std::string PlacePad::warning() const {
    if (hits_.empty()) return {};
    std::string s;
    for (size_t i = 0; i < hits_.size() && i < 3; ++i)
        if (const art::PlanGroup* g = scene_ ? scene_->find(hits_[i]) : nullptr) s += (s.empty() ? "" : ", ") + trName(g->name);
    if (hits_.size() > 3) s += tr(" y ") + std::to_string(hits_.size() - 3) + tr(" más");
    return tr("pisa ") + s;
}
void PlacePad::check() {
    placed_ = comic::moved(item_, spot_);
    hits_ = scene_ ? comic::clashes(*scene_, placed_) : std::vector<art::Id>{};
    busy_ = true;
    const double v[] = {spot_.at.x, spot_.at.y, spot_.turn};
    for (int i = 0; i < 3; ++i) if (std::fabs(gtk_spin_button_get_value(GTK_SPIN_BUTTON(spin_[i])) - v[i]) > 0.004) gtk_spin_button_set_value(GTK_SPIN_BUTTON(spin_[i]), v[i]);
    busy_ = false;
    const std::string bad = warning();
    char* text = !ready() ? g_strdup("") : bad.empty() ? g_markup_printf_escaped("<span foreground='#0b7a36'>● %s</span>", tr("Sitio libre")) : g_markup_printf_escaped("<span foreground='#c4161c' weight='bold'>⚠ %s</span>", (char(std::toupper(static_cast<unsigned char>(bad[0]))) + bad.substr(1)).c_str());
    gtk_label_set_markup(GTK_LABEL(state_), text);
    g_free(text);
    gtk_widget_set_tooltip_text(state_, bad.empty() ? nullptr : bad.c_str());
    gtk_widget_queue_draw(area_);
}
void PlacePad::showAll() {
    const size_t k = size_t(art::PlanSide::Top);
    Point2 lo{1e300, 1e300}, hi{-1e300, -1e300};
    const auto take = [&](const Point2& p) { lo = {std::min(lo.x, p.x), std::min(lo.y, p.y)}; hi = {std::max(hi.x, p.x), std::max(hi.y, p.y)}; };
    if (ready()) { take(placed_.groups[0].lo[k]); take(placed_.groups[0].hi[k]); }
    if (eye_.on) { take(eye_.pos); take(eye_.to); }
    if (scene_) {
        Point2 a, b;
        if (scene_->bounds(art::PlanSide::Top, a, b)) { take(a); take(b); }
        if (lo.x < hi.x) scene_->reachBorders(lo, hi, 45);
    }
    if (!(lo.x < hi.x)) return;
    center_ = {(lo.x + hi.x) / 2, (lo.y + hi.y) / 2};
    const PlanFrame f = frame();
    framed_ = f.w > 40;                              // sin tamaño todavía: se repite al dibujar
    metres_ = std::clamp(std::max((hi.y - lo.y) * 1.15, (hi.x - lo.x) * 1.12 * f.h / f.w), 6.0, 2000.0);
    gtk_widget_queue_draw(area_);
}
void PlacePad::draw(cairo_t* cr, int w, int) {
    if (!framed_ && w > 40) showAll();
    const PlanFrame f = frame();
    art::Plan all;
    if (scene_) all = *scene_;
    if (ready()) {
        const auto base = uint32_t(all.groups.size());
        const size_t first = all.pieces.size();
        for (art::PlanPiece p : placed_.pieces) { p.group = base; all.pieces.push_back(std::move(p)); }
        art::PlanGroup g = placed_.groups[0];
        g.first = first;
        all.groups.push_back(std::move(g));
    }
    const PlanMark mark{hits_.empty(), hits_};
    drawPlan(cr, all, f, ready() ? comic::kPlaced : 0, 0, {}, &mark);
    drawEye(cr, f, eye_);
    if (!ready()) return;
    // Hacia dónde da la fachada: el frente de cada elemento mira a -Y.
    const double t = spot_.turn * G_PI / 180, fx = std::sin(t), fy = -std::cos(t);
    double reach = 0;
    for (const art::PlanPiece& p : placed_.pieces) for (const Point2& v : p.hull[0]) reach = std::max(reach, (v.x - spot_.at.x) * fx + (v.y - spot_.at.y) * fy);
    const Point2 e = f.toScreen({spot_.at.x + fx * reach, spot_.at.y + fy * reach});
    const double ux = fx, uy = -fy;
    cairo_new_path(cr);
    cairo_move_to(cr, e.x + ux * 16, e.y + uy * 16);
    cairo_line_to(cr, e.x + ux * 5 - uy * 8, e.y + uy * 5 + ux * 8);
    cairo_line_to(cr, e.x + ux * 5 + uy * 8, e.y + uy * 5 - ux * 8);
    cairo_close_path(cr);
    if (hits_.empty()) cairo_set_source_rgb(cr, 0.05, 0.52, 0.24); else cairo_set_source_rgb(cr, 0.86, 0.12, 0.12);
    cairo_fill(cr);
}
