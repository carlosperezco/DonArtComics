#include "artcore/i18n.hpp"
#include "landedit.hpp"
#include <algorithm>
#include <cmath>
#include "artcore/building.hpp"
#include "shelf.hpp"
using art::tr;
namespace comic {
using art::LandItem;
using art::Point2;
using Kind = art::LandItem::Kind;
namespace {
constexpr double kEdge = 1400;                           // no se dibuja más lejos: es el horizonte
constexpr size_t kMostPoints = 400, kMostItems = 300;
double dist(const Point2& a, const Point2& b) { return std::hypot(a.x - b.x, a.y - b.y); }
double toLine(const std::vector<Point2>& l, bool closed, const Point2& p) {
    double best = 1e300;
    for (size_t i = 0; i + (closed ? 0 : 1) < l.size(); ++i) {
        const Point2 &a = l[i], &b = l[(i + 1) % l.size()];
        const double dx = b.x - a.x, dy = b.y - a.y, t = std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / std::max(dx * dx + dy * dy, 1e-12), 0.0, 1.0);
        best = std::min(best, dist(p, {a.x + dx * t, a.y + dy * t}));
    }
    return best;
}
bool inside(const std::vector<Point2>& r, const Point2& p) {
    bool in = false;
    for (size_t i = 0, j = r.size() - 1; i < r.size(); j = i++)
        if ((r[i].y > p.y) != (r[j].y > p.y) && p.x < r[i].x + (p.y - r[i].y) / (r[j].y - r[i].y) * (r[j].x - r[i].x)) in = !in;
    return in;
}
Kind kindOf(LandEdit::Tool t) { return t == LandEdit::Tool::Road ? Kind::Road : t == LandEdit::Tool::Beyond ? Kind::Beyond : t == LandEdit::Tool::Crossing ? Kind::Crossing : Kind::Zone; }
}  // namespace

LandEdit::LandEdit(art::Terrain t) : land_(std::move(t)) {}
Point2 LandEdit::fit(Point2 p) const {
    const double g = grid > 0 ? grid : 0.05;
    const auto one = [&](double v) { return std::clamp(std::round(v / g) * g, -kEdge, kEdge); };
    return {one(p.x), one(p.y)};
}
bool LandEdit::sound(const LandItem& i) const {
    if (i.kind != Kind::Zone && i.kind != Kind::Beyond) return true;
    const std::vector<Point2> r = art::landOutline(i);
    return r.size() < 3 || (!art::crossesItself(r) && std::fabs(art::landArea(r)) > 0.01);
}
void LandEdit::keep(const char* key) {
    if (*key && last_ == key && !undo_.empty()) { redo_.clear(); return; }
    undo_.push_back(std::make_shared<const art::Terrain>(land_));
    if (undo_.size() > 200) undo_.erase(undo_.begin());
    redo_.clear();
    last_ = key;
    touched_ = true;
}
void LandEdit::restore(std::shared_ptr<const art::Terrain> t) {
    land_ = *t;
    if (chosen_ >= int(land_.items.size())) chosen_ = -1;
    point_ = -1;
    last_.clear();
    dragging_ = false;
}
bool LandEdit::undo() {
    if (drawing()) return back();                        // mientras se dibuja, deshacer es quitar el último punto
    if (undo_.empty()) return false;
    redo_.push_back(std::make_shared<const art::Terrain>(land_));
    restore(undo_.back());
    undo_.pop_back();
    return true;
}
bool LandEdit::redo() {
    if (!canRedo()) return false;
    undo_.push_back(std::make_shared<const art::Terrain>(land_));
    restore(redo_.back());
    redo_.pop_back();
    return true;
}
void LandEdit::change(const char* key, const std::function<void(art::Terrain&)>& f) {
    art::Terrain t = land_;
    f(t);
    if (chosen_ >= 0 && size_t(chosen_) < t.items.size() && !sound(t.items[size_t(chosen_)]) && sound(land_.items[size_t(chosen_)])) {
        message_ = tr("Así el borde se cruzaría consigo mismo: separa antes un poco los puntos");
        return;
    }
    keep((std::string(key).empty() ? std::string() : key + std::to_string(chosen_)).c_str());
    land_ = std::move(t);
    if (chosen_ >= int(land_.items.size())) chosen_ = -1;
}
void LandEdit::setTool(Tool t) {
    cancel();
    tool_ = t;
    if (t != Tool::Select) { chosen_ = point_ = -1; }
}
void LandEdit::choose(int i) {
    chosen_ = i >= 0 && i < int(land_.items.size()) ? i : -1;
    point_ = -1;
    last_.clear();
}
void LandEdit::prepare(const LandItem& like) {
    like_ = like;
    if (drawing()) { const auto p = draft_.points; draft_ = like; draft_.points = p; draft_.kind = kindOf(tool_); }
}
std::vector<Point2> LandEdit::middles() const {
    std::vector<Point2> out;
    const LandItem* i = item();
    if (!i || i->kind == Kind::Crossing) return out;
    const auto& p = i->points;
    const size_t n = i->kind == Kind::Zone ? p.size() : p.size() - 1;
    if (!i->curved) { for (size_t k = 0; k < n; ++k) { const Point2 b = p[(k + 1) % p.size()]; out.push_back({(p[k].x + b.x) / 2, (p[k].y + b.y) / 2}); } return out; }
    // En una curva, el que está sobre ella: el que queda a medio camino entre los dos puntos.
    const std::vector<Point2> l = art::landLine(*i);
    size_t at = 0;
    for (size_t k = 0; k < n; ++k) {
        const Point2 b = p[(k + 1) % p.size()];
        size_t end = at + 1;
        while (end < l.size() && dist(l[end], b) > 1e-6) ++end;
        out.push_back(l[std::min((at + end) / 2, l.size() - 1)]);
        at = end;
    }
    return out;
}
int LandEdit::hit(Point2 p, double reach) const {
    int best = -1;
    int rank = -1;
    for (int i = 0; i < int(land_.items.size()); ++i) {
        const LandItem& q = land_.items[size_t(i)];
        bool on = false;
        int r = 0;
        if (q.kind == Kind::Crossing) { on = dist(q.points[0], p) < std::max(reach * 1.5, 1.8); r = 2; }
        else if (q.kind == Kind::Road) {
            on = toLine(art::roadLine(q), false, p) < std::max(q.width / 2 + q.walk, reach); r = 1;
        } else { const auto ring = art::landOutline(q); on = inside(ring, p) || toLine(q.kind == Kind::Zone ? ring : art::landLine(q), q.kind == Kind::Zone, p) < reach; }
        if (on && r >= rank) { best = i; rank = r; }
    }
    return best;
}
void LandEdit::move(Point2 p, double reach) {
    mouse_ = fit(p);
    closing_ = drawing() && draft_.kind == Kind::Zone && canClose() && dist(p, draft_.points[0]) < reach * 1.3;
}
void LandEdit::press(Point2 raw, double reach, bool twice) {
    dragging_ = moved_ = false;
    reach_ = reach;
    move(raw, reach);
    const Point2 p = mouse_;
    if (tool_ == Tool::Crossing) {
        if (twice) return;
        double best = 1e300;
        for (const LandItem& i : land_.items) if (i.kind == Kind::Road) best = std::min(best, toLine(art::roadLine(i), false, p) - i.width / 2 - i.walk);
        if (best > 3) { message_ = tr("El paso de cebra va sobre una calle: haz clic en ella"); return; }
        if (land_.items.size() >= kMostItems) { message_ = tr("Ya hay demasiados elementos en este terreno"); return; }
        keep("");
        LandItem i;
        i.kind = Kind::Crossing;
        i.name = tr("Paso de cebra");
        i.points = {p};
        land_.items.push_back(std::move(i));
        return;
    }
    if (tool_ != Tool::Select) {
        if (twice) { finish(); return; }                 // el primer clic ya puso el punto
        if (closing_) { finish(); return; }
        if (!drawing()) { draft_ = like_; draft_.points.clear(); draft_.kind = kindOf(tool_); }
        if (drawing() && dist(draft_.points.back(), p) < 1e-6) return;
        if (draft_.points.size() >= kMostPoints) { message_ = tr("Son demasiados puntos: ciérralo y sigue con otro"); return; }
        draft_.points.push_back(p);
        return;
    }
    last_.clear();
    if (LandItem* i = chosen_ < 0 ? nullptr : &land_.items[size_t(chosen_)]) {
        int at = -1;
        double best = reach;
        for (size_t k = 0; k < i->points.size(); ++k) if (dist(i->points[k], raw) <= best) { best = dist(i->points[k], raw); at = int(k); }
        if (at >= 0) {
            point_ = at;
            if (twice && i->kind != Kind::Crossing) return;
            dragging_ = true;
            from_ = raw;
            start_ = i->points;
            return;
        }
        const std::vector<Point2> mids = middles();
        for (size_t k = 0; k < mids.size() && i->points.size() < kMostPoints; ++k)
            if (dist(mids[k], raw) <= reach) {
                keep("");
                i->points.insert(i->points.begin() + long(k) + 1, fit(mids[k]));
                if (!sound(*i)) i->points[k + 1] = mids[k];
                point_ = int(k) + 1;
                dragging_ = moved_ = true;               // ya está guardado para deshacer
                from_ = raw;
                start_ = i->points;
                return;
            }
    }
    choose(hit(raw, reach));
    if (chosen_ >= 0) { dragging_ = true; from_ = raw; start_ = land_.items[size_t(chosen_)].points; }
}
void LandEdit::drag(Point2 p) {
    mouse_ = fit(p);
    if (!dragging_ || chosen_ < 0) return;
    if (!moved_ && dist(p, from_) < reach_ * 0.5) return;            // un clic con pulso
    LandItem next = land_.items[size_t(chosen_)];
    next.points = start_;
    if (point_ >= 0) next.points[size_t(point_)] = fit(p);
    else {
        Point2 by = fit({p.x - from_.x, p.y - from_.y});
        for (const Point2& q : start_) { by.x = std::clamp(by.x, -kEdge - q.x, kEdge - q.x); by.y = std::clamp(by.y, -kEdge - q.y, kEdge - q.y); }
        for (Point2& q : next.points) q = {q.x + by.x, q.y + by.y};
    }
    if (!sound(next)) return;                            // se queda en el último sitio bueno
    if (!moved_) keep("");
    moved_ = true;
    land_.items[size_t(chosen_)] = std::move(next);
}
void LandEdit::release() { dragging_ = moved_ = false; }
bool LandEdit::finish() {
    if (!drawing()) return false;
    if (!canClose()) { message_ = draft_.kind == Kind::Zone ? tr("Una zona necesita al menos tres puntos") : tr("Hacen falta al menos dos puntos"); return false; }
    if (!sound(draft_)) { message_ = tr("El borde se cruza consigo mismo: quita puntos con Retroceso o termina en otro sitio"); return false; }
    if (land_.items.size() >= kMostItems) { message_ = tr("Ya hay demasiados elementos en este terreno"); return false; }
    keep("");
    const auto free_ = [&](const std::string& n) { return std::none_of(land_.items.begin(), land_.items.end(), [&](const LandItem& i) { return i.name == n; }); };
    const std::string base = draft_.name.empty() ? draft_.kind == Kind::Road ? (draft_.material == "asfalto" ? tr("Calle") : tr("Camino")) : tr(art::landMaterial(draft_.material).label) : draft_.name;
    draft_.name = base;
    for (int k = 2; !free_(draft_.name); ++k) draft_.name = base + " " + std::to_string(k);
    land_.items.push_back(std::move(draft_));
    draft_ = {};
    closing_ = false;
    tool_ = Tool::Select;                                // ya se pueden retocar sus puntos
    choose(int(land_.items.size()) - 1);
    return true;
}
bool LandEdit::back() {
    if (!drawing()) return false;
    draft_.points.pop_back();
    closing_ = false;
    return true;
}
void LandEdit::cancel() { draft_ = {}; closing_ = false; release(); }
bool LandEdit::eraseItem() {
    if (chosen_ < 0) return false;
    keep("");
    land_.items.erase(land_.items.begin() + chosen_);
    choose(-1);
    return true;
}
bool LandEdit::erasePoint() {
    if (chosen_ < 0 || point_ < 0) return false;
    LandItem i = land_.items[size_t(chosen_)];
    if (i.points.size() <= i.least()) { message_ = tr("No se pueden quitar más puntos; para borrarlo entero, usa «Borrar»"); return true; }
    i.points.erase(i.points.begin() + point_);
    if (!sound(i)) { message_ = tr("Sin ese punto el borde se cruzaría consigo mismo"); return true; }
    keep("");
    land_.items[size_t(chosen_)] = std::move(i);
    point_ = -1;
    return true;
}
bool LandEdit::raise(bool up) {
    // Solo cuenta el orden entre zonas: las calles van siempre encima.
    const auto zone = [&](int i) { const Kind k = land_.items[size_t(i)].kind; return k == Kind::Zone || k == Kind::Beyond; };
    if (chosen_ < 0 || !zone(chosen_)) return false;
    int to = chosen_ + (up ? 1 : -1);
    while (to >= 0 && to < int(land_.items.size()) && !zone(to)) to += up ? 1 : -1;
    if (to < 0 || to >= int(land_.items.size())) return false;
    keep("");
    std::swap(land_.items[size_t(chosen_)], land_.items[size_t(to)]);
    chosen_ = to;
    return true;
}
void LandEdit::duplicate() {
    if (chosen_ < 0 || land_.items.size() >= kMostItems) return;
    keep("");
    LandItem i = land_.items[size_t(chosen_)];
    for (Point2& p : i.points) p = {std::clamp(p.x + 2, -kEdge, kEdge), std::clamp(p.y - 2, -kEdge, kEdge)};
    const std::string base = i.name;
    for (int k = 2; std::any_of(land_.items.begin(), land_.items.end(), [&](const LandItem& q) { return q.name == i.name; }); ++k) i.name = base + " " + std::to_string(k);
    land_.items.push_back(std::move(i));
    choose(int(land_.items.size()) - 1);
}

std::vector<art::Id> oldGrounds(const art::Scene& s) {
    std::vector<art::Id> out;
    for (const art::Node& n : s.nodes()) {
        art::Vec3 lo, hi;
        if (n.parent || n.building || n.body || n.creature || n.jointed || !s.bounds(n.id, lo, hi, true)) continue;
        if (hi.z - lo.z < 1 && std::min(hi.x - lo.x, hi.y - lo.y) > 6 && lo.z < 0.1 && hi.z < 0.6) out.push_back(n.id);
    }
    return out;
}
art::Id applyTerrain(art::Scene& s, const art::Terrain& t, bool dropOld, const std::string& name) {
    // Altura del suelo en un punto, contando solo suelos.
    const auto heights = [&](const std::vector<art::Id>& items) {
        art::Scene w = s;
        const std::vector<art::Id> old = oldGrounds(s);
        const art::Id land = terrainOf(s);
        for (const art::Node& n : s.nodes()) {
            const bool ground = std::any_of(old.begin(), old.end(), [&](art::Id g) { return g == n.id || s.isAncestor(g, n.id); }) || (land && (land == n.id || s.isAncestor(land, n.id)));
            art::Node& q = *w.find(n.id);
            if (ground) q.locked = false; else if (!n.parent) q.visible = false;
        }
        std::vector<double> h;
        art::Camera down;
        down.ortho = true;
        down.orthoHeight = 1;
        for (const art::Id i : items) {
            const art::Vec3 p = s.find(i)->local.pos;
            down.pose = art::Camera::lookAt({p.x, p.y, 5}, {p.x, p.y, 0}, {0, 1, 0});
            const art::Hit at = art::pick(w, down, 100, 100, 50, 50);
            h.push_back(at.node ? at.point.z : 0);
        }
        return h;
    };
    const std::vector<art::Id> old = oldGrounds(s);
    std::vector<art::Id> items;
    for (const art::Node& n : s.nodes()) if (!n.parent && std::fabs(n.local.pos.z) < 0.6 && n.id != terrainOf(s) && std::find(old.begin(), old.end(), n.id) == old.end()) items.push_back(n.id);
    const std::vector<double> before = heights(items);
    if (dropOld)
        for (const art::Id g : old) {
            std::vector<art::Id> carried;                // lo que alguien le había unido se queda en la escena
            for (const art::Node& n : s.nodes()) if (n.unit && n.id != g && n.parent && s.unitOf(n.parent) == g) carried.push_back(n.id);
            for (const art::Id c : carried) s.attach(c, 0);
            s.remove(g);
        }
    art::Id id = terrainOf(s);
    if (!id) { art::Node n; n.name = name.empty() ? tr("Terreno") : name; id = s.add(std::move(n)); }
    else if (!name.empty()) s.find(id)->name = name;
    s.find(id)->local = {};
    art::Building b;
    b.kind = "terreno";
    b.land = std::make_shared<const art::Terrain>(t);
    art::setBuilding(s, id, b);
    const std::vector<double> after = heights(items);
    for (size_t k = 0; k < items.size(); ++k)
        if (std::fabs(std::as_const(s).find(items[k])->local.pos.z - before[k]) < 0.03 && std::fabs(after[k] - before[k]) > 0.02) s.find(items[k])->local.pos.z += after[k] - before[k];
    return id;
}
}  // namespace comic
