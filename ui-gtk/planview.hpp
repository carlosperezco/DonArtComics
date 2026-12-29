// Dibujo del plano con cairo: primero los rellenos, después todas las líneas y al final lo elegido.
#pragma once
#include <cairo.h>
#include <functional>
#include "artcore/plan.hpp"
struct PlanFrame {                 // qué trozo del plano se ve
    art::PlanSide side = art::PlanSide::Top;
    double w = 0, h = 0;           // píxeles
    art::Point2 center;            // metros
    double metres = 9;             // alto visible
    std::function<void(cairo_t*)> under;   // otro suelo en lugar de los del plano: el terreno que se edita
    double scale() const { return h / metres; }
    art::Point2 toScreen(const art::Point2& p) const { return {w / 2 + (p.x - center.x) * scale(), h / 2 - (p.y - center.y) * scale()}; }
    art::Point2 toPlan(double x, double y) const { return {center.x + (x - w / 2) / scale(), center.y - (y - h / 2) / scale()}; }
};
// Cámara del panel, vista desde arriba. half: media abertura, en radianes.
struct PlanEye { bool on = false; art::Point2 pos, to; double half = 0; };
void drawEye(cairo_t* cr, const PlanFrame& f, const PlanEye& eye, double tint = 0.10);
// Elemento que se está colocando: verde si cabe; si no, rojo, con lo que pisa.
struct PlanMark { bool fits = true; std::vector<art::Id> hits; };
// group: conjunto elegido; node: pieza elegida (0 o el propio conjunto si no hay).
void drawPlan(cairo_t* cr, const art::Plan& plan, const PlanFrame& f, art::Id group, art::Id node, const std::vector<art::Id>& pieces, const PlanMark* mark = nullptr);
