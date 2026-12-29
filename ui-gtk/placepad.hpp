// Plano para elegir dónde va un elemento nuevo: se arrastra, se gira y avisa si pisa algo.
#pragma once
#include <gtk/gtk.h>
#include <functional>
#include <memory>
#include <string>
#include "placement.hpp"
#include "planview.hpp"
class PlacePad {
public:
    PlacePad();
    GtkWidget* widget() const { return box_; }
    using Eye = PlanEye;
    void setScene(std::shared_ptr<const art::Plan> scene, const Eye& eye);
    void setItem(art::Plan item);                         // sin moverlo de sitio
    void setSpot(const comic::Spot& s, bool frame);       // frame: además, encuadra
    void clear();
    bool ready() const { return !item_.groups.empty(); }
    const comic::Spot& spot() const { return spot_; }
    const std::vector<art::Id>& hits() const { return hits_; }
    std::string warning() const;                          // vacío si no pisa nada
    std::function<void()> findSpot;                       // botón «Buscar hueco»
private:
    void draw(cairo_t* cr, int w, int h);
    void check();
    void showAll();
    void spun();
    PlanFrame frame() const;
    GtkWidget *box_ = nullptr, *area_ = nullptr, *state_ = nullptr;
    GtkWidget* spin_[3] = {nullptr, nullptr, nullptr};
    std::shared_ptr<const art::Plan> scene_;
    art::Plan item_, placed_;
    comic::Spot spot_;
    std::vector<art::Id> hits_;
    Eye eye_;
    art::Point2 center_, startSpot_, startCenter_;
    double metres_ = 20, startX_ = 0, startY_ = 0, mouseX_ = 0, mouseY_ = 0;
    bool busy_ = false, moving_ = false, framed_ = false;
};
