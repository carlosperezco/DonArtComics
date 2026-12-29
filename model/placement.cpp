#include "placement.hpp"
#include <algorithm>
#include <cmath>
#include "artcore/building.hpp"
#include "artcore/detmath.hpp"
namespace comic {
using art::Point2;
using Hull = std::vector<Point2>;
constexpr size_t kTop = size_t(art::PlanSide::Top), kFront = size_t(art::PlanSide::Front);
namespace {
struct Box { double x0 = 1e300, x1 = -1e300, y0 = 1e300, y1 = -1e300; };
Box boxOf(const Hull& h) {
    Box b;
    for (const Point2& p : h) { b.x0 = std::min(b.x0, p.x); b.x1 = std::max(b.x1, p.x); b.y0 = std::min(b.y0, p.y); b.y1 = std::max(b.y1, p.y); }
    return b;
}
constexpr double kTouch = 0.02;                      // metros: rozarse no es chocar
// Dos contornos convexos se separan si hay una recta entre ellos, paralela a algún lado.
bool overlap(const Hull& a, const Hull& b) {
    if (a.size() < 3 || b.size() < 3) return false;
    for (const auto& [p, q] : {std::pair{&a, &b}, std::pair{&b, &a}})
        for (size_t i = 0; i < p->size(); ++i) {
            const Point2 &s = (*p)[i], &e = (*p)[(i + 1) % p->size()];
            const double nx = e.y - s.y, ny = s.x - e.x, l = std::sqrt(nx * nx + ny * ny);   // hacia fuera
            if (l < 1e-9) continue;
            double least = 1e300;
            for (const Point2& v : *q) least = std::min(least, ((v.x - s.x) * nx + (v.y - s.y) * ny) / l);
            if (least > -kTouch) return false;
        }
    return true;
}
struct Solid { const Hull* hull; Box box; double z0, z1; };
std::vector<Solid> solids(const art::Plan& p, const art::PlanGroup& g) {
    std::vector<Solid> out;
    for (size_t i = g.first; i < g.first + g.count; ++i) {
        const Box v = boxOf(p.pieces[i].hull[kFront]);
        if (v.y1 < 0.12 && g.kind != art::PlanGroup::Kind::Building) continue;                // una alfombra, un tapón
        out.push_back({&p.pieces[i].hull[kTop], boxOf(p.pieces[i].hull[kTop]), v.y0, v.y1});
    }
    return out;
}
}  // namespace
Spot freeSpot(const Comic& c, uint32_t scene, const Panel& view, const art::Scene& from, art::Id root, bool air) {
    const Point2 aim{view.target.x, view.target.y}, eye{view.camera.pose.pos.x, view.camera.pose.pos.y};
    if (air || scene >= c.project.scenes.size()) return {aim, 0};
    const art::Plan plan = art::planOf(c.project.scenes[scene]), item = itemPlan(from, root);
    if (item.groups.empty()) return {aim, 0};
    if (const art::Node* n = from.find(root); n->building && n->building->kind == "terreno") return {};       // el terreno, siempre en el centro
    const Point2 lo = item.groups[0].lo[kTop], hi = item.groups[0].hi[kTop];
    const double size = std::max(hi.x - lo.x, hi.y - lo.y);
    const bool house = item.groups[0].kind == art::PlanGroup::Kind::Building || size > 4;
    double dx = aim.x - eye.x, dy = aim.y - eye.y;
    const double away = std::hypot(dx, dy);
    if (away > 0.5) { dx /= away; dy /= away; } else { dx = 0; dy = 1; }
    // Por la calzada pasan coches: ahí no se propone una casa.
    std::vector<const Hull*> roads;
    if (house) for (const art::PlanPiece& p : plan.pieces) if (p.busy && !p.label.empty()) roads.push_back(&p.hull[kTop]);
    const auto good = [&](const Point2& at) {
        const double ahead = (at.x - eye.x) * dx + (at.y - eye.y) * dy;
        if (away > 0.5 && ahead < size * 0.6 + std::min(1.0, away * 0.2)) return false;        // encima de la cámara, o detrás
        if (house && away > 0.5 && ahead < away - 0.1) return false;                              // taparía lo que se mira
        const art::Plan put = moved(item, {at, 0});
        const Hull base{put.groups[0].lo[kTop], {put.groups[0].hi[kTop].x, put.groups[0].lo[kTop].y}, put.groups[0].hi[kTop], {put.groups[0].lo[kTop].x, put.groups[0].hi[kTop].y}};
        for (const Hull* r : roads) if (overlap(base, *r)) return false;
        return clashes(plan, put).empty();
    };
    const double step = std::clamp(size * 0.12, 0.25, 1.5);
    for (int ring = 0; ring * step <= 60 && ring < 60; ++ring) {
        // En cada distancia, primero hacia el fondo y luego abriéndose a los lados.
        const int turns = ring ? 2 * std::min(3 + ring * 2, 18) : 1;
        for (int k = 0; k < turns; ++k) {
            const auto [s, co] = art::det::sincos((k % 2 ? 1 : -1) * ((k + 1) / 2) * 2 * art::kPi / turns);
            const double r = ring * step;
            const Point2 at{aim.x + (dx * co - dy * s) * r, aim.y + (dx * s + dy * co) * r};
            if (good(at)) return {{std::round(at.x * 20) / 20, std::round(at.y * 20) / 20}, 0};
        }
    }
    return {aim, 0};
}
art::Plan itemPlan(const art::Scene& from, art::Id root) {
    art::Scene only;
    only.find(only.copySubtree(from, root, 0))->local.pos = {};
    art::Plan p = art::planOf(only);
    if (p.groups.empty()) return p;
    // Una habitación llega con sus muebles, que cuentan aparte: aquí todo es uno.
    art::PlanGroup& g = p.groups[0];
    for (const art::PlanGroup& o : p.groups)
        for (size_t k = 0; k < 3; ++k) { g.lo[k] = {std::min(g.lo[k].x, o.lo[k].x), std::min(g.lo[k].y, o.lo[k].y)}; g.hi[k] = {std::max(g.hi[k].x, o.hi[k].x), std::max(g.hi[k].y, o.hi[k].y)}; }
    p.groups.resize(1);
    g.node = kPlaced;
    g.locked = false;
    g.first = 0;
    g.count = p.pieces.size();
    for (art::PlanPiece& q : p.pieces) { q.node = kPlaced; q.group = 0; }
    return p;
}
art::Plan moved(const art::Plan& item, const Spot& s) {
    art::Plan p = item;
    const auto [sn, cs] = art::det::sincos(art::rad(s.turn));
    for (art::PlanGroup& g : p.groups) { g.lo[kTop] = {1e300, 1e300}; g.hi[kTop] = {-1e300, -1e300}; }
    for (art::PlanPiece& q : p.pieces) {
        art::PlanGroup& g = p.groups[q.group];
        for (Point2& v : q.hull[kTop]) {
            v = {v.x * cs - v.y * sn + s.at.x, v.x * sn + v.y * cs + s.at.y};
            g.lo[kTop] = {std::min(g.lo[kTop].x, v.x), std::min(g.lo[kTop].y, v.y)};
            g.hi[kTop] = {std::max(g.hi[kTop].x, v.x), std::max(g.hi[kTop].y, v.y)};
        }
    }
    return p;
}
std::vector<art::Id> clashes(const art::Plan& scene, const art::Plan& placed) {
    std::vector<art::Id> out;
    if (placed.groups.empty() || placed.groups[0].floor) return out;
    const art::PlanGroup& mine = placed.groups[0];
    const std::vector<Solid> a = solids(placed, mine);
    for (const art::PlanGroup& g : scene.groups) {
        using Kind = art::PlanGroup::Kind;
        if (g.floor || g.kind == Kind::Ground || (g.kind == Kind::Room && mine.kind != Kind::Building && mine.kind != Kind::Room)) continue;
        if (g.lo[kTop].x > mine.hi[kTop].x || g.hi[kTop].x < mine.lo[kTop].x || g.lo[kTop].y > mine.hi[kTop].y || g.hi[kTop].y < mine.lo[kTop].y) continue;
        const std::vector<Solid> b = solids(scene, g);
        const bool hit = std::any_of(a.begin(), a.end(), [&](const Solid& p) {
            return std::any_of(b.begin(), b.end(), [&](const Solid& q) {
                return p.box.x0 < q.box.x1 && p.box.x1 > q.box.x0 && p.box.y0 < q.box.y1 && p.box.y1 > q.box.y0 && p.z0 < q.z1 - kTouch && p.z1 > q.z0 + kTouch && overlap(*p.hull, *q.hull);
            });
        });
        if (hit) out.push_back(g.node);
    }
    return out;
}
}  // namespace comic
