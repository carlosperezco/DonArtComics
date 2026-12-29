#include "planview.hpp"
#include "app.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
using art::PlanGroup;
using art::PlanPiece;
using art::Point2;
namespace {
struct Ink { double r, g, b; };
Ink inkOf(const PlanGroup& g) {
    if (g.kind == PlanGroup::Kind::Person) return {0.25, 0.45, 0.80};
    if (g.kind == PlanGroup::Kind::Animal) return {0.55, 0.38, 0.70};
    return {g.color.r / 255.0, g.color.g / 255.0, g.color.b / 255.0};
}
}  // namespace
void drawPlan(cairo_t* cr, const art::Plan& plan, const PlanFrame& f, art::Id chosen, art::Id node, const std::vector<art::Id>& parts, const PlanMark* mark) {
    const size_t k = size_t(f.side);
    cairo_set_source_rgb(cr, 0.97, 0.97, 0.96);
    cairo_paint(cr);
    const Point2 a = f.toPlan(0, f.h), b = f.toPlan(f.w, 0);
    const auto path = [&](const std::vector<Point2>& h) {
        for (size_t i = 0; i < h.size(); ++i) { const Point2 p = f.toScreen(h[i]); if (i) cairo_line_to(cr, p.x, p.y); else cairo_move_to(cr, p.x, p.y); }
        cairo_close_path(cr);
    };
    const auto shape = [&](const PlanGroup& g) {
        cairo_new_path(cr);
        for (size_t i = g.first; i < g.first + g.count; ++i) if (!plan.pieces[i].inner[k]) path(plan.pieces[i].hull[k]);
    };
    // Contorno del conjunto: se traza cada pieza y se borra lo que cae dentro.
    const auto silhouette = [&](const PlanGroup& g, double width) {
        const Point2 p = f.toScreen({g.lo[k].x, g.hi[k].y}), q = f.toScreen({g.hi[k].x, g.lo[k].y});
        cairo_save(cr);
        cairo_rectangle(cr, p.x - width - 2, p.y - width - 2, q.x - p.x + 2 * width + 4, q.y - p.y + 2 * width + 4);
        cairo_clip(cr);
        cairo_push_group(cr);
        shape(g);
        cairo_set_line_width(cr, width * 2);
        cairo_stroke_preserve(cr);
        cairo_set_operator(cr, CAIRO_OPERATOR_CLEAR);
        cairo_fill(cr);
        cairo_pop_group_to_source(cr);
        cairo_paint(cr);
        cairo_restore(cr);
    };
    const auto seen = [&](const PlanGroup& g) { return g.lo[k].x < b.x && g.hi[k].x > a.x && g.lo[k].y < b.y && g.hi[k].y > a.y; };
    std::vector<const PlanGroup*> list;
    for (const PlanGroup& g : plan.groups) if (seen(g)) list.push_back(&g);
    // Lo grande primero, para que lo pequeño quede encima.
    std::stable_sort(list.begin(), list.end(), [&](const PlanGroup* x, const PlanGroup* y) { return x->area(f.side) > y->area(f.side); });
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    if (f.under) { cairo_save(cr); f.under(cr); cairo_restore(cr); }
    // Suelos desde arriba: cada parte con su color y su borde (calzada, bordillos, aceras, pasos de cebra).
    const bool above = f.side == art::PlanSide::Top;
    for (const PlanGroup* g : list) {
        if (!above || !g->floor || f.under) continue;
        std::vector<const PlanPiece*> flat;
        for (size_t i = g->first; i < g->first + g->count; ++i) flat.push_back(&plan.pieces[i]);
        std::stable_sort(flat.begin(), flat.end(), [](const PlanPiece* x, const PlanPiece* y) { return x->top < y->top; });
        for (const PlanPiece* p : flat) {
            if (p->hull[k].size() < 3) continue;
            double x0 = 1e300, x1 = -1e300, y0 = 1e300, y1 = -1e300;
            for (const Point2& q : p->hull[k]) { x0 = std::min(x0, q.x); x1 = std::max(x1, q.x); y0 = std::min(y0, q.y); y1 = std::max(y1, q.y); }
            const double thin = std::min(x1 - x0, y1 - y0) * f.scale();
            const auto soft = [&](uint8_t v, double much) { return 1 - much * (1 - v / 255.0); };    // aclarado, para que resalte lo demás
            cairo_new_path(cr);
            if (p->rings.empty()) path(p->hull[k]); else for (const auto& r : p->rings) path(r);
            cairo_set_fill_rule(cr, CAIRO_FILL_RULE_EVEN_ODD);
            cairo_set_source_rgb(cr, soft(p->color.r, 0.45), soft(p->color.g, 0.45), soft(p->color.b, 0.45));
            cairo_fill_preserve(cr);
            if (thin < 1.5 || thin > 4) {
                cairo_set_source_rgba(cr, p->color.r / 255.0 * 0.55, p->color.g / 255.0 * 0.55, p->color.b / 255.0 * 0.55, thin < 1.5 ? 0.5 : 0.85);
                cairo_set_line_width(cr, thin < 1.5 ? 0.6 : 1);
                cairo_stroke(cr);
            }
            cairo_set_fill_rule(cr, CAIRO_FILL_RULE_WINDING);
        }
    }
    // Si todo lo que se ve es un mismo suelo, hacia dónde queda lo demás: "mar, a 33 m".
    struct Hint { std::string text; Point2 at; double area; };
    std::vector<Hint> hints;
    if (above && !f.under) {
        const Point2 mid{(a.x + b.x) / 2, (a.y + b.y) / 2};
        bool border = false;
        for (const PlanGroup* g : list) {
            if (!g->floor || g->count < 2) continue;
            for (size_t i = g->first; i < g->first + g->count; ++i) {
                const auto& h = plan.pieces[i].hull[k];
                if (h.size() < 3) continue;
                // Lados que cruzan la vista, y punto del contorno más cercano a su centro.
                Point2 best;
                double least = 1e300;
                for (size_t j = 0; j < h.size(); ++j) {
                    const Point2 &p = h[j], &q = h[(j + 1) % h.size()];
                    double t0 = 0, t1 = 1;
                    for (const auto& [o, d, lo, hi] : {std::array<double, 4>{p.x, q.x - p.x, a.x, b.x}, std::array<double, 4>{p.y, q.y - p.y, a.y, b.y}}) {
                        if (std::fabs(d) < 1e-12) { if (o < lo || o > hi) t1 = -1; continue; }
                        const double u = (lo - o) / d, v = (hi - o) / d;
                        t0 = std::max(t0, std::min(u, v)); t1 = std::min(t1, std::max(u, v));
                    }
                    border |= t0 <= t1;
                    const double dx = q.x - p.x, dy = q.y - p.y, t = std::clamp(((mid.x - p.x) * dx + (mid.y - p.y) * dy) / std::max(dx * dx + dy * dy, 1e-12), 0.0, 1.0);
                    const Point2 c{p.x + dx * t, p.y + dy * t};
                    const double l = std::hypot(c.x - mid.x, c.y - mid.y);
                    if (l < least) { least = l; best = c; }
                }
                double size = 0;
                for (size_t j = 2; j < h.size(); ++j) size += std::fabs((h[j - 1].x - h[0].x) * (h[j].y - h[0].y) - (h[j - 1].y - h[0].y) * (h[j].x - h[0].x)) / 2;
                const bool outside = best.x < a.x || best.x > b.x || best.y < a.y || best.y > b.y;
                bool in = true;                         // estamos encima de esta parte: no hay que indicarla
                for (size_t j = 0; j < h.size() && in; ++j) { const Point2 &p = h[j], &q = h[(j + 1) % h.size()]; in = (q.x - p.x) * (mid.y - p.y) - (q.y - p.y) * (mid.x - p.x) >= 0; }
                if (outside && !in && size > 100 && !plan.pieces[i].label.empty()) {
                    char far_[32];
                    std::snprintf(far_, sizeof far_, tr(", a %.0f m"), least);
                    hints.push_back({trName(plan.pieces[i].label) + far_, best, size});
                }
            }
        }
        if (border) hints.clear();
        std::stable_sort(hints.begin(), hints.end(), [](const Hint& x, const Hint& y) { return x.area > y.area; });
        if (hints.size() > 1) hints.resize(1);
    }
    // Encima de los suelos, la cuadrícula: de 1, 2, 5, 10... metros, la que deje al menos 24 píxeles.
    double cell = 0.1;
    for (int i = 0; cell * f.scale() < 24; ++i) cell *= i % 3 == 1 ? 2.5 : 2;
    cairo_set_line_width(cr, 1);
    for (int pass = 0; pass < 2; ++pass) {
        cairo_set_source_rgba(cr, 0.35, 0.38, 0.48, pass ? 0.42 : 0.15);
        for (double v = std::ceil(a.x / cell) * cell; v <= b.x; v += cell) if ((std::fabs(v) < cell / 2) == (pass == 1)) { const double x = std::floor(f.toScreen({v, 0}).x) + 0.5; cairo_move_to(cr, x, 0); cairo_line_to(cr, x, f.h); }
        for (double v = std::ceil(a.y / cell) * cell; v <= b.y; v += cell) if ((std::fabs(v) < cell / 2) == (pass == 1)) { const double y = std::floor(f.toScreen({0, v}).y) + 0.5; cairo_move_to(cr, 0, y); cairo_line_to(cr, f.w, y); }
        cairo_stroke(cr);
    }
    for (const PlanGroup* g : list) {
        if (g->kind == PlanGroup::Kind::Room || (above && g->floor) || (f.under && g->kind == PlanGroup::Kind::Ground)) continue;
        const Ink c = inkOf(*g);
        cairo_set_source_rgba(cr, c.r, c.g, c.b, g->kind == PlanGroup::Kind::Ground ? 0.12 : g->kind == PlanGroup::Kind::Building ? 0.18 : 0.32);
        shape(*g);
        cairo_fill(cr);
    }
    const PlanGroup* main = nullptr;
    for (const PlanGroup* g : list) {
        if (g->node == chosen) { main = g; continue; }
        if (g->kind == PlanGroup::Kind::Ground || (above && g->floor)) continue;
        const Ink c = inkOf(*g);
        if (g->kind == PlanGroup::Kind::Room) {
            shape(*g);
            cairo_set_source_rgba(cr, 0.35, 0.36, 0.42, 0.7);
            cairo_set_line_width(cr, 1);
            cairo_stroke(cr);
            continue;
        }
        const double d = g->kind == PlanGroup::Kind::Person || g->kind == PlanGroup::Kind::Animal ? 0.7 : 0.45;
        cairo_set_source_rgb(cr, c.r * d, c.g * d, c.b * d);
        silhouette(*g, 1.1);
    }
    const auto label = [&](const PlanGroup& g, bool strong) {
        const Point2 p = f.toScreen({g.lo[k].x, g.hi[k].y}), q = f.toScreen({g.hi[k].x, g.lo[k].y});
        cairo_text_extents_t e;
        cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, strong ? CAIRO_FONT_WEIGHT_BOLD : CAIRO_FONT_WEIGHT_NORMAL);
        cairo_set_font_size(cr, strong ? 12 : 10);
        const std::string name = trName(g.name);
        cairo_text_extents(cr, name.c_str(), &e);
        const double x = std::clamp((p.x + q.x - e.width) / 2, 3.0, std::max(3.0, f.w - e.width - 3)), y = std::clamp(p.y - 6, 13.0, std::max(13.0, f.h - 4));
        cairo_move_to(cr, x, y);
        cairo_text_path(cr, name.c_str());
        cairo_set_source_rgba(cr, 1, 1, 1, 0.85);
        cairo_set_line_width(cr, 3);
        cairo_stroke_preserve(cr);
        if (strong && mark && mark->fits) cairo_set_source_rgb(cr, 0.04, 0.42, 0.20);
        else if (strong) cairo_set_source_rgb(cr, 0.80, 0.10, 0.25); else cairo_set_source_rgb(cr, 0.25, 0.27, 0.32);
        cairo_fill(cr);
    };
    for (const PlanGroup* g : list)
        if (g != main && (g->kind == PlanGroup::Kind::Person || g->kind == PlanGroup::Kind::Animal) && (g->hi[k].x - g->lo[k].x + g->hi[k].y - g->lo[k].y) * f.scale() > 50) label(*g, false);
    for (const Hint& h : hints) {                   // una flecha en el borde de la vista
        const Point2 c{f.w / 2, f.h / 2}, t = f.toScreen(h.at);
        const double dx = t.x - c.x, dy = t.y - c.y, l = std::max(std::hypot(dx, dy), 1e-9), ux = dx / l, uy = dy / l;
        const double run = std::min(std::fabs(ux) > 1e-9 ? (f.w / 2 - 12) / std::fabs(ux) : 1e300, std::fabs(uy) > 1e-9 ? (f.h / 2 - 12) / std::fabs(uy) : 1e300);
        const Point2 e{c.x + ux * run, c.y + uy * run};
        cairo_new_path(cr);
        cairo_move_to(cr, e.x, e.y);
        cairo_line_to(cr, e.x - ux * 13 - uy * 8, e.y - uy * 13 + ux * 8);
        cairo_line_to(cr, e.x - ux * 13 + uy * 8, e.y - uy * 13 - ux * 8);
        cairo_close_path(cr);
        cairo_set_source_rgb(cr, 0.10, 0.36, 0.55);
        cairo_fill(cr);
        cairo_text_extents_t x;
        cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
        cairo_set_font_size(cr, 12);
        cairo_text_extents(cr, h.text.c_str(), &x);
        cairo_move_to(cr, std::clamp(e.x - ux * 26 - (ux > 0.4 ? x.width : ux < -0.4 ? 0 : x.width / 2), 4.0, std::max(4.0, f.w - x.width - 4)), std::clamp(e.y - uy * 26 + 4, 14.0, f.h - 6));
        cairo_text_path(cr, h.text.c_str());
        cairo_set_source_rgba(cr, 1, 1, 1, 0.9);
        cairo_set_line_width(cr, 3);
        cairo_stroke_preserve(cr);
        cairo_set_source_rgb(cr, 0.10, 0.36, 0.55);
        cairo_fill(cr);
    }
    const auto tone = [&](double alpha) { if (mark && mark->fits) cairo_set_source_rgba(cr, 0.05, 0.52, 0.24, alpha); else cairo_set_source_rgba(cr, 0.86, 0.12, mark ? 0.12 : 0.30, alpha); };
    if (mark) {
        for (const PlanGroup* g : list) {
            if (std::find(mark->hits.begin(), mark->hits.end(), g->node) == mark->hits.end()) continue;
            shape(*g);
            tone(0.18);
            cairo_fill(cr);
            tone(1);
            silhouette(*g, 1.8);
            label(*g, true);
        }
        if (main) { shape(*main); tone(0.28); cairo_fill(cr); }
    }
    if (!main) return;
    const bool piece = node && node != chosen;
    tone(1);
    if (main->kind == PlanGroup::Kind::Room) { shape(*main); cairo_set_line_width(cr, 2.5); cairo_stroke(cr); }
    else {       // gruesa, pero sin tapar lo que es muy pequeño
        const double px = std::min(main->hi[k].x - main->lo[k].x, main->hi[k].y - main->lo[k].y) * f.scale();
        silhouette(*main, piece ? 1.6 : std::clamp(px * 0.12, 2.0, 3.2));
    }
    if (piece) {
        cairo_new_path(cr);
        for (size_t i = main->first; i < main->first + main->count; ++i) if (std::binary_search(parts.begin(), parts.end(), plan.pieces[i].node)) path(plan.pieces[i].hull[k]);
        cairo_set_source_rgba(cr, 0.86, 0.12, 0.30, 0.25);
        cairo_fill_preserve(cr);
        cairo_set_source_rgb(cr, 0.86, 0.12, 0.30);
        cairo_set_line_width(cr, 3.2);
        cairo_stroke(cr);
    }
    label(*main, true);
}
void drawEye(cairo_t* cr, const PlanFrame& f, const PlanEye& eye, double tint) {
    if (!eye.on) return;
    const Point2 a = f.toScreen(eye.pos);
    const double dir = std::atan2(eye.to.y - eye.pos.y, eye.to.x - eye.pos.x), reach = 400 * f.scale();
    cairo_new_path(cr);
    cairo_set_source_rgba(cr, 0.95, 0.5, 0.05, tint);
    cairo_move_to(cr, a.x, a.y);
    for (const double s : {-1.0, 1.0}) cairo_line_to(cr, a.x + std::cos(dir + s * eye.half) * reach, a.y - std::sin(dir + s * eye.half) * reach);
    cairo_close_path(cr);
    cairo_fill_preserve(cr);
    cairo_set_source_rgba(cr, 0.95, 0.5, 0.05, 0.6);
    cairo_set_line_width(cr, 1);
    cairo_stroke(cr);
    cairo_rectangle(cr, std::clamp(a.x, 7.0, std::max(7.0, f.w - 7)) - 5, std::clamp(a.y, 7.0, std::max(7.0, f.h - 7)) - 5, 10, 10);
    cairo_set_source_rgb(cr, 0.95, 0.5, 0.05); cairo_fill_preserve(cr);
    cairo_set_source_rgb(cr, 1, 1, 1); cairo_set_line_width(cr, 1.5); cairo_stroke(cr);
}
