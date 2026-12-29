// Dónde se pone un elemento nuevo: sitio en el plano, giro y con qué choca. Sin interfaz.
#pragma once
#include "artcore/plan.hpp"
#include "shelf.hpp"
namespace comic {
struct Spot { art::Point2 at; double turn = 0; };    // metros, y grados alrededor de la vertical
constexpr art::Id kPlaced = 0xFFFFFFFEu;             // identificador del elemento nuevo en su plano
// Sitio que se elegiría solo: ante la cámara y sin pisar a nadie si se puede.
Spot freeSpot(const Comic& c, uint32_t scene, const Panel& view, const art::Scene& from, art::Id root, bool air);
// Plano del elemento solo, visto desde arriba, con su origen en (0, 0).
art::Plan itemPlan(const art::Scene& from, art::Id root);
// Ese plano, en su sitio. Solo vale para la vista superior.
art::Plan moved(const art::Plan& item, const Spot& s);
// Conjuntos de la escena que ocupan el mismo espacio. Suelos y habitaciones no estorban.
std::vector<art::Id> clashes(const art::Plan& scene, const art::Plan& placed);
}  // namespace comic
