#include "shelf.hpp"
#include "artcore/i18n.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include "artcore/building.hpp"
#include "artcore/creature.hpp"
#include "artcore/detmath.hpp"
#include "artcore/plan.hpp"
using art::tr;
namespace comic {
using art::Json;
using art::Vec3;
namespace {
constexpr const char* kThumbVersion = "3";     // súbelo si cambia el dibujo de los elementos
struct Named { Section section; const char *key, *title; };
const Named kNames[kSections] = {{Section::People, "personajes", "Personajes"}, {Section::Fantasy, "fantasia", "Fantasía"}, {Section::Animals, "animales", "Animales"},
                                 {Section::Objects, "objetos", "Objetos"}, {Section::Structures, "estructuras", "Estructuras"}, {Section::Ground, "terreno", "Terreno"}};
bool starts(const std::string& s, const char* with) { return s.rfind(with, 0) == 0; }
Section sectionOf(const std::string& ref, const Json& j) {
    const std::string said = j.string("section", ""), group = j.string("group", "");
    for (const Named& n : kNames) if (said == n.key) return n.section;
    if (starts(ref, "characters/")) {
        if (group == "Fantasía" || group == "Criaturas") return Section::Fantasy;
        const std::string rig = j.string("rig", "humano");
        if (rig == "humano") return Section::People;
        return rig == "dragon" || rig == "monstruo" || rig == "pegaso" || rig == "tiranosaurio" ? Section::Fantasy : Section::Animals;
    }
    if (group == "Cuentos y fantasía") return Section::Fantasy;
    if (group == "Casas y edificios" || group == "Edificios configurables" || starts(group, "Interiores / Habitaciones")) return Section::Structures;
    if (!j["building"].isNull()) {
        const std::string kind = j["building"].string("kind", "");
        if (kind == "terreno") return Section::Ground;
        if (kind.empty() || kind == "habitacion") return Section::Structures;
    }
    return Section::Objects;
}
Bench empty(const std::string& style, double aspect) {
    Bench b;
    b.comic = Comic::create({});
    b.comic.style = style;
    b.comic.pages[1].panels.assign(1, Panel::rectangle({0, 0, 110 * std::clamp(aspect, 0.2, 5.0), 110}));
    b.comic.newScene(1, 0);
    art::Scene& s = b.comic.project.scenes[b.comic.pages[1].panels[0].scene];
    s.skyTop = {214, 222, 232};
    s.skyBottom = {246, 248, 250};
    return b;
}
}  // namespace
const char* sectionName(Section s) { return tr(kNames[size_t(s)].title); }

std::vector<ShelfItem> shelfItems(const art::Library& lib) {
    std::vector<ShelfItem> out;
    for (const char* category : {"characters", "objects"})
        for (const std::string& ref : lib.list(category))
            try {
                const Json j = lib.load(ref);
                ShelfItem i{ref, tr(j.string("name", ref)), j.string("group", ""), sectionOf(ref, j), lib.mine(ref)};
                if (i.group.empty()) i.group = i.mine ? "Guardados por mí" : "Otros";
                if (starts(i.group, "Interiores / ")) i.group = i.group.substr(13);
                out.push_back(std::move(i));
            } catch (const std::exception&) {}       // un archivo estropeado no impide ver los demás
    std::sort(out.begin(), out.end(), [](const ShelfItem& a, const ShelfItem& b) {
        if (a.section != b.section) return a.section < b.section;
        const std::string ga = plainText(a.group), gb = plainText(b.group);
        if (ga != gb) return ga < gb;
        const std::string na = plainText(a.name), nb = plainText(b.name);
        return na != nb ? na < nb : a.ref < b.ref;
    });
    return out;
}
std::string plainText(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        const auto c = static_cast<unsigned char>(s[i]);
        if (c == 0xC3 && i + 1 < s.size()) {         // letras latinas con acento: U+00C0 a U+00FF
            static const char* base = "aaaaaaaceeeeiiiidnooooo*ouuuuyts";
            const unsigned k = static_cast<unsigned char>(s[++i]) & 0x1F;
            out += base[k];
        } else out += c >= 'A' && c <= 'Z' ? char(c + 32) : char(c);
    }
    return out;
}
bool matches(const ShelfItem& i, const std::string& wanted) {
    const std::string in = plainText(i.name + " " + tr(i.group)), w = plainText(wanted);
    for (size_t a = 0; a < w.size();) {
        const size_t b = std::min(w.find(' ', a), w.size());
        if (b > a && in.find(w.substr(a, b - a)) == std::string::npos) return false;
        a = b + 1;
    }
    return true;
}

bool ShelfNotes::favorite(const std::string& ref) const { return std::find(favorites.begin(), favorites.end(), ref) != favorites.end(); }
void ShelfNotes::toggle(const std::string& ref) {
    const auto at = std::find(favorites.begin(), favorites.end(), ref);
    if (at != favorites.end()) favorites.erase(at); else favorites.insert(favorites.begin(), ref);
}
void ShelfNotes::used(const std::string& ref) {
    recent.erase(std::remove(recent.begin(), recent.end(), ref), recent.end());
    recent.insert(recent.begin(), ref);
    if (recent.size() > 60) recent.resize(60);
}
ShelfNotes loadNotes(const art::fs::path& file) {
    ShelfNotes n;
    try {
        const Json j = Json::parse(art::readFile(file, size_t(1) << 20));
        for (const auto& [key, to] : {std::pair{"favorites", &n.favorites}, std::pair{"recent", &n.recent}})
            if (!j[key].isNull()) for (const Json& r : j[key].items()) to->push_back(r.string());
    } catch (const std::exception&) { n = {}; }
    return n;
}
void saveNotes(const ShelfNotes& n, const art::fs::path& file) {
    Json j = Json::object();
    for (const auto& [key, from] : {std::pair{"favorites", &n.favorites}, std::pair{"recent", &n.recent}}) {
        Json a = Json::array();
        for (const std::string& r : *from) a.push(r);
        j.set(key, std::move(a));
    }
    art::fs::create_directories(file.parent_path());
    art::writeFile(file, j.dump());
}

Bench makeBench(const art::Library& lib, const std::string& ref, const std::string& style, double aspect) {
    Bench b = empty(style, aspect);
    Panel& p = b.comic.pages[1].panels[0];
    art::Scene& s = b.comic.project.scenes[p.scene];
    b.root = lib.instantiate(s, ref, "", {});
    s.find(b.root)->name = tr(s.find(b.root)->name);
    frameItem(s, b.root, p);
    return b;
}
Bench makeBench(const Comic::Person& who, const std::string& style, double aspect) {
    Bench b = empty(style, aspect);
    Panel& p = b.comic.pages[1].panels[0];
    art::Scene& s = b.comic.project.scenes[p.scene];
    art::Node root;
    root.name = who.name; root.person = who.key; root.rig = "humano"; root.jointed = true;
    root.face = std::make_shared<const art::Face>();
    b.root = s.add(std::move(root));
    art::setBody(s, b.root, *who.body);
    frameItem(s, b.root, p);
    return b;
}
void frameItem(const art::Scene& s, art::Id id, Panel& view) {
    if (frameRoom(s, id, view)) return;
    Vec3 lo, hi;
    art::Scene seen = s;                             // sin lo que no se ve: las alas abiertas de un dragón que las lleva plegadas
    std::unordered_set<art::Id> hidden;
    for (const art::Node& n : s.nodes()) if (!n.visible && s.isAncestor(id, n.id) && n.id != id) hidden.insert(n.id);
    if (!hidden.empty()) seen.prune(hidden);
    if (!seen.bounds(id, lo, hi)) return;
    // De una calle o una playa enteras no se distinguiría nada: se mira su centro.
    const bool flat = hi.z - lo.z < 1 && std::min(hi.x - lo.x, hi.y - lo.y) > 6;
    if (flat) {
        // O, mejor, donde cambia: la orilla de la playa.
        art::Point2 a, b;
        a = b = {std::clamp(0.0, lo.x, hi.x), std::clamp(0.0, lo.y, hi.y)};
        art::planOf(seen).reachBorders(a, b, 60);
        const double far_ = std::max(b.x - a.x, b.y - a.y), wide = terrainOf(s) ? 26 : 9;       // un terreno dibujado se ve más entero
        const Vec3 m{(a.x + b.x) / 2 * (far_ > 9 ? 2 : 1), (a.y + b.y) / 2 * (far_ > 9 ? 2 : 1), 0};
        for (double Vec3::*k : {&Vec3::x, &Vec3::y}) { lo.*k = std::max(lo.*k, m.*k - wide); hi.*k = std::min(hi.*k, m.*k + wide); }
    }
    const Vec3 mid = (lo + hi) * 0.5;
    const Vec3 dir = art::normalized(flat ? Vec3{0.45, -0.8, 0.75} : s.find(id)->jointed ? Vec3{0.45, -1, 0.16} : Vec3{0.6, -1, 0.42});
    const Rect b = view.box();
    view.camera.fovY = art::rad(30);
    view.camera.ortho = false;
    const auto [sn, cs] = art::det::sincos(view.camera.fovY / 2);
    const double ty = sn / cs, tx = ty * b.w / std::max(b.h, 1e-6);
    const art::Mat4 toView = art::Camera::lookAt(mid + dir, mid).matrix().rigidInverse();
    double away = 0.1;
    for (int i = 0; i < 8; ++i) {                    // la distancia a la que caben las ocho esquinas
        const Vec3 q = toView.point({i & 1 ? hi.x : lo.x, i & 2 ? hi.y : lo.y, i & 4 ? hi.z : lo.z});
        away = std::max({away, std::fabs(q.x) / tx + q.z + 1, std::fabs(q.y) / ty + q.z + 1});
    }
    away = std::max(away * 1.05, 0.12);
    view.target = mid;
    view.camera.nearZ = std::min(0.05, away * 0.1);
    view.camera.pose = art::Camera::lookAt(mid + dir * away, mid);
}
std::string thumbKey(const art::Library& lib, const std::string& ref, const Json& style, int size) {
    uint64_t h = 1469598103934665603ull;
    for (const std::string& part : {std::string(kThumbVersion), ref, lib.load(ref).dump(), style.dump(), std::to_string(size)})
        for (const char c : part + '\n') h = (h ^ static_cast<unsigned char>(c)) * 1099511628211ull;
    char name[24];
    std::snprintf(name, sizeof name, "%016llx", static_cast<unsigned long long>(h));
    return name;
}
art::Image thumbnail(const Bench& b, const art::Style& style, int size, int threads, std::function<bool()> cancelled) {
    const Panel& p = b.comic.pages[1].panels[0];
    art::RenderSettings rs;
    rs.width = rs.height = size;
    rs.samples = 2;
    rs.threads = threads;
    rs.cancelled = std::move(cancelled);
    rs.dpi = size * 0.55;                            // línea fina: se verá pequeño
    return art::render(b.comic.project.scenes[p.scene], p.camera, style, rs);
}

art::Id terrainOf(const art::Scene& s) {
    for (const art::Node& n : s.nodes()) if (n.building && n.building->kind == "terreno") return n.id;
    return 0;
}
std::vector<art::Color> objectColors(const art::Scene& s, art::Id unit) {
    std::vector<std::pair<art::Color, int>> all;
    for (const art::Node& n : s.nodes()) {
        if (n.made || n.skinned() || n.shape.type == art::ShapeType::None || s.unitOf(n.id) != unit) continue;
        const auto at = std::find_if(all.begin(), all.end(), [&](const auto& c) { return c.first.r == n.color.r && c.first.g == n.color.g && c.first.b == n.color.b; });
        if (at == all.end()) all.push_back({n.color, 1}); else ++at->second;
    }
    std::stable_sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    std::vector<art::Color> out;
    for (const auto& c : all) out.push_back(c.first);
    return out;
}
void recolor(art::Scene& s, art::Id unit, art::Color from, art::Color to) {
    std::vector<art::Id> ids;
    for (const art::Node& n : std::as_const(s).nodes())
        if (!n.made && !n.skinned() && n.color.r == from.r && n.color.g == from.g && n.color.b == from.b && s.unitOf(n.id) == unit) ids.push_back(n.id);
    for (const art::Id id : ids) s.find(id)->color = to;
}
}  // namespace comic
