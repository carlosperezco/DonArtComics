#include "artcore/i18n.hpp"
#include "artcore/building.hpp"
#include "landedit.hpp"
#include "placement.hpp"
#include <algorithm>
#include <stdexcept>
using art::tr;
namespace comic {
using art::Json;
[[noreturn]] static void bad(const std::string& s) { throw std::runtime_error(tr("cómic: ") + s); }

bool PageFormat::valid() const {
    return width >= 20 && width <= 1000 && height >= 20 && height <= 3000 && bleed >= 0 && bleed <= 20 && margin >= 0 &&
           gutter >= 0 && gutter <= 50 && margin * 2 + 10 <= std::min(width, height);
}
const std::vector<PageFormat>& formatPresets() {
    static const std::vector<PageFormat> p{
        {},
        {"A4", 210, 297, 3.2, 12, 4},
        {"A5", 148, 210, 3.2, 9, 3.5},
        {"Manga (B6)", 128, 182, 3.2, 9, 3},
        {"Libro 6 x 9 pulgadas", 152.4, 228.6, 3.2, 10, 4},
        {"Cuadrado 21 cm", 210, 210, 3.2, 12, 4}};
    return p;
}
Rect Panel::box() const {
    double x0 = 1e30, y0 = 1e30, x1 = -1e30, y1 = -1e30;
    for (const Vec2& p : points) { x0 = std::min(x0, p.x); y0 = std::min(y0, p.y); x1 = std::max(x1, p.x); y1 = std::max(y1, p.y); }
    return {x0, y0, x1 - x0, y1 - y0};
}
void Panel::setBox(const Rect& r) {
    const Rect o = box();
    const double w = std::max(r.w, 2.0), h = std::max(r.h, 2.0);
    for (Vec2& p : points) p = {r.x + (p.x - o.x) * w / o.w, r.y + (p.y - o.y) * h / o.h};
}
bool Panel::contains(Vec2 p) const {
    if (ellipse) {
        const Rect b = box();
        const double u = (p.x - b.x) / b.w * 2 - 1, v = (p.y - b.y) / b.h * 2 - 1;
        return u * u + v * v <= 1;
    }
    bool in = false;
    for (size_t i = 0, j = points.size() - 1; i < points.size(); j = i++) {
        const Vec2 a = points[i], b = points[j];
        if ((a.y > p.y) != (b.y > p.y) && p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x) in = !in;
    }
    return in;
}
Panel Panel::rectangle(const Rect& r) {
    Panel p;
    p.points = {{r.x, r.y}, {r.x + r.w, r.y}, {r.x + r.w, r.y + r.h}, {r.x, r.y + r.h}};
    p.target = {0, 0, 1};
    p.camera.pose = art::Camera::lookAt({5, -10, 3}, p.target);
    return p;
}
Panel Panel::oval(const Rect& r) { Panel p = rectangle(r); p.ellipse = true; return p; }
Panel Panel::triangle(const Rect& r) {
    Panel p = rectangle(r);
    p.points = {{r.x + r.w / 2, r.y}, {r.x + r.w, r.y + r.h}, {r.x, r.y + r.h}};
    return p;
}

Comic Comic::create(const PageFormat& f) {
    if (!f.valid()) bad(tr("formato de página no válido"));
    Comic c;
    c.format = f;
    c.pages.resize(2);
    c.pages[0].role = Role::Cover;
    c.pages[1].role = Role::Back;
    for (Page& p : c.pages) {
        p.panels.push_back(Panel::rectangle(c.fullPage()));
        p.panels[0].border.visible = false;
    }
    c.addPage(3, 1);
    return c;
}
Rect Comic::fullPage() const { return {-format.bleed, -format.bleed, format.width + 2 * format.bleed, format.height + 2 * format.bleed}; }
std::vector<Rect> Comic::grid(int rows, int cols, const std::vector<Merge>& merges) const {
    if (rows < 1 || cols < 1 || rows > 20 || cols > 20) bad(tr("número de filas o columnas no válido"));
    const double g = format.gutter, w = (format.width - 2 * format.margin - g * (cols - 1)) / cols,
                 h = (format.height - 2 * format.margin - g * (rows - 1)) / rows;
    if (w < 2 || h < 2) bad(tr("no caben tantos paneles en este formato"));
    std::vector<int> owner(size_t(rows * cols), -1);
    for (size_t m = 0; m < merges.size(); ++m) {
        const Merge& k = merges[m];
        if (k.row < 0 || k.col < 0 || k.rows < 1 || k.cols < 1 || k.row + k.rows > rows || k.col + k.cols > cols) bad(tr("celdas agrupadas fuera de la tabla"));
        for (int r = k.row; r < k.row + k.rows; ++r)
            for (int c = k.col; c < k.col + k.cols; ++c) {
                int& o = owner[size_t(r * cols + c)];
                if (o >= 0) bad(tr("dos grupos de celdas se solapan"));
                o = int(m);
            }
    }
    std::vector<Rect> out;
    for (int r = 0; r < rows; ++r)
        for (int c = 0; c < cols; ++c) {
            const int o = owner[size_t(r * cols + c)];
            int rs = 1, cs = 1;
            if (o >= 0) {
                const Merge& k = merges[size_t(o)];
                if (k.row != r || k.col != c) continue;
                rs = k.rows; cs = k.cols;
            }
            out.push_back({format.margin + c * (w + g), format.margin + r * (h + g), w * cs + g * (cs - 1), h * rs + g * (rs - 1)});
        }
    return out;
}
int Comic::applyGrid(size_t page, const std::vector<Rect>& cells) {
    auto& ps = pages.at(page).panels;
    const int removed = std::max(0, int(ps.size()) - int(cells.size()));
    if (removed) ps.resize(cells.size());
    for (size_t i = 0; i < cells.size(); ++i) {
        if (i >= ps.size()) addPanel(page, Panel::rectangle(cells[i]));
        else ps[i].points = Panel::rectangle(cells[i]).points, ps[i].ellipse = false;
    }
    return removed;
}
size_t Comic::addPage(int rows, int cols) {
    const auto cells = grid(rows, cols);
    size_t at = pages.size();
    if (at && pages.back().role == Role::Back) --at;
    pages.insert(pages.begin() + long(at), Page{});
    applyGrid(at, cells);
    return at;
}
void Comic::removePage(size_t page) {
    if (pages.at(page).role != Role::Inner) bad(tr("la portada y la contraportada no se pueden quitar"));
    pages.erase(pages.begin() + long(page));
}
size_t Comic::addPanel(size_t page, Panel p) {
    if (p.points.size() < 3) bad(tr("un panel necesita al menos 3 puntos"));
    p.scene = kNoScene;
    for (size_t k = page + 1; k-- > 0;) {  // borde del último panel, sin difuminado
        if (pages.at(k).role != Role::Inner || pages[k].panels.empty()) continue;
        p.border = pages[k].panels.back().border;
        p.border.feather = 0;
        break;
    }
    auto& ps = pages.at(page).panels;
    ps.push_back(std::move(p));
    return ps.size() - 1;
}
static std::string freeName(const std::vector<art::Scene>& all, const std::string& base) {
    for (int i = 1;; ++i) {
        const std::string n = base + " " + std::to_string(i);
        if (std::none_of(all.begin(), all.end(), [&](const art::Scene& s) { return s.name == n; })) return n;
    }
}
void Comic::newScene(size_t page, size_t panel) {
    Panel& p = pages.at(page).panels.at(panel);
    art::Scene s;
    s.name = freeName(project.scenes, tr("Escena"));
    s.lights.push_back({tr("Sol"), {0.75, -0.7, 1.0}, 1, true});
    p.scene = uint32_t(project.scenes.size());
    p.camera = Panel::rectangle({0, 0, 1, 1}).camera;
    p.target = {0, 0, 1};
    project.scenes.push_back(std::move(s));
}
void Comic::useScene(size_t page, size_t panel, uint32_t scene) {
    const art::Scene& s = project.scenes.at(scene);
    Panel& p = pages.at(page).panels.at(panel);
    // Punto de vista de partida: el del último panel que la usa hasta aquí.
    const Panel* from = nullptr;
    for (size_t i = 0; i < pages.size() && (i <= page || !from); ++i)
        for (const Panel& q : pages[i].panels) if (&q != &p && q.scene == scene) from = &q;
    if (from) { p.camera = from->camera; p.target = from->target; }
    else if (!s.cameras.empty()) {
        p.camera = s.cameras[0];
        p.target = p.camera.pose.pos + p.camera.pose.rot.rotate({0, 0, -8});
    } else if (p.blank()) {
        const Panel d = Panel::rectangle({0, 0, 1, 1});
        p.camera = d.camera; p.target = d.target;
    }
    p.scene = scene;
}
void Comic::copyScene(size_t page, size_t panel, uint32_t scene) {
    useScene(page, panel, scene);
    art::Scene s = project.scenes[scene];
    s.name = freeName(project.scenes, s.name + tr(" copia"));
    pages[page].panels[panel].scene = uint32_t(project.scenes.size());
    project.scenes.push_back(std::move(s));
}
void Comic::detachScene(size_t page, size_t panel) {
    Panel& p = pages.at(page).panels.at(panel);
    if (p.blank() || sceneUsers(p.scene) < 2) return;
    art::Scene s = project.scenes.at(p.scene);
    s.name = freeName(project.scenes, s.name + tr(" copia"));
    p.scene = uint32_t(project.scenes.size());
    project.scenes.push_back(std::move(s));
}
void Comic::mergePanels(size_t page, size_t a, size_t b) {
    auto& ps = pages.at(page).panels;
    if (a == b) bad(tr("elige dos paneles distintos"));
    const Rect p = ps.at(a).box(), q = ps.at(b).box();
    const double x0 = std::min(p.x, q.x), y0 = std::min(p.y, q.y), x1 = std::max(p.x + p.w, q.x + q.w), y1 = std::max(p.y + p.h, q.y + q.h);
    ps[a].points = Panel::rectangle({x0, y0, x1 - x0, y1 - y0}).points;
    ps[a].ellipse = false;
    ps.erase(ps.begin() + long(b));
}
void Comic::setFormat(const PageFormat& f) {
    if (!f.valid()) bad(tr("formato de página no válido"));
    // Lineal a trozos: el sangrado cae en el sangrado y el margen en el margen.
    const auto map = [](double v, double w0, double b0, double m0, double w1, double b1, double m1) {
        const double from[6] = {-b0, 0, m0, w0 - m0, w0, w0 + b0}, to[6] = {-b1, 0, m1, w1 - m1, w1, w1 + b1};
        if (v < from[0]) return to[0] + v - from[0];
        if (v > from[5]) return to[5] + v - from[5];
        for (int i = 0; i < 5; ++i)
            if (v <= from[i + 1] && from[i + 1] > from[i]) return to[i] + (v - from[i]) * (to[i + 1] - to[i]) / (from[i + 1] - from[i]);
        return to[5];
    };
    const auto move = [&](Vec2 v) {
        return Vec2{map(v.x, format.width, format.bleed, format.margin, f.width, f.bleed, f.margin),
                    map(v.y, format.height, format.bleed, format.margin, f.height, f.bleed, f.margin)};
    };
    for (Page& pg : pages) {
        for (Panel& p : pg.panels) for (Vec2& v : p.points) v = move(v);
        for (Text& t : pg.texts) {  // se recolocan sin deformar ni cambiar el cuerpo de letra
            const Vec2 a{t.box.x + t.box.w / 2, t.box.y + t.box.h / 2}, b = move(a);
            t.box.x += b.x - a.x; t.box.y += b.y - a.y;
            t.tail = move(t.tail);
        }
        for (Picture& t : pg.pictures) {
            const Vec2 a{t.box.x + t.box.w / 2, t.box.y + t.box.h / 2}, b = move(a);
            t.box.x += b.x - a.x; t.box.y += b.y - a.y;
        }
    }
    format = f;
}
std::string Comic::addAsset(std::string bytes) {
    const std::string name = art::assetName(bytes);
    if (assets.count(name)) return name;
    auto a = std::make_shared<Asset>();
    a->image = art::decodeImage(bytes);
    a->bytes = std::move(bytes);
    assets[name] = std::move(a);
    return name;
}
Picture Comic::placePicture(const std::string& asset, const Rect& r) const {
    const art::Bitmap& b = assets.at(asset)->image;
    const double k = std::min(r.w / b.width, r.h / b.height), w = b.width * k, h = b.height * k;
    Picture p;
    p.asset = asset;
    p.box = {r.x + (r.w - w) / 2, r.y + (r.h - h) / 2, w, h};
    return p;
}
double Comic::resolution(const Picture& p) const {
    const auto a = assets.find(p.asset);
    if (a == assets.end()) return 0;
    return std::min(a->second->image.width / p.box.w, a->second->image.height / p.box.h) * 25.4;
}
int Comic::sceneUsers(uint32_t s) const {
    int n = 0;
    for (const Page& pg : pages) for (const Panel& p : pg.panels) n += p.scene == s;
    return n;
}
int Comic::dropUnusedScenes() {
    std::vector<uint32_t> to(project.scenes.size());
    std::vector<art::Scene> keep;
    for (uint32_t i = 0; i < to.size(); ++i)
        if (sceneUsers(i)) { to[i] = uint32_t(keep.size()); keep.push_back(std::move(project.scenes[i])); }
    const int gone = int(to.size() - keep.size());
    project.scenes = std::move(keep);
    for (Page& pg : pages) for (Panel& p : pg.panels) if (!p.blank()) p.scene = to[p.scene];
    return gone;
}

static const char* const kRoles[] = {"cover", "inner", "back"};
static const char* const kLines[] = {"straight", "natural", "curved"};
static const char* const kBalloons[] = {"speech", "thought", "shout", "whisper", "caption", "none"};
template <size_t N> static int word(const char* const (&names)[N], const std::string& s) {
    for (size_t i = 0; i < N; ++i) if (s == names[i]) return int(i);
    bad(tr("valor desconocido: ") + s);
}
static double ranged(const Json& j, const char* k, double def, double lo, double hi) {
    const double v = j.number(k, def);
    if (!(v >= lo && v <= hi)) bad(std::string(tr("valor fuera de rango: ")) + k);
    return v;
}
Json formatToJson(const PageFormat& f) {
    Json o = Json::object();
    o.set("name", f.name);
    o.set("width", f.width); o.set("height", f.height);
    o.set("bleed", f.bleed); o.set("margin", f.margin); o.set("gutter", f.gutter);
    return o;
}
PageFormat formatFromJson(const Json& j) {
    PageFormat f;
    if (j.isNull()) return f;
    f.name = j.string("name", f.name);
    f.width = j.number("width", f.width); f.height = j.number("height", f.height);
    f.bleed = j.number("bleed", f.bleed); f.margin = j.number("margin", f.margin); f.gutter = j.number("gutter", f.gutter);
    if (!f.valid()) bad(tr("formato de página no válido"));
    return f;
}
static Json textToJson(const Text& t) {
    Json o = Json::object(), b = Json::array(), q = Json::array();
    for (const double v : {t.box.x, t.box.y, t.box.w, t.box.h}) b.push(v);
    for (const double v : {t.tail.x, t.tail.y}) q.push(v);
    o.set("balloon", kBalloons[int(t.balloon)]);
    o.set("text", t.text); o.set("font", t.font);
    o.set("size", t.size); o.set("spacing", t.spacing); o.set("align", t.align);
    o.set("upper", t.upper); o.set("autoHeight", t.autoHeight);
    o.set("box", std::move(b)); o.set("angle", t.angle);
    o.set("color", art::colorToJson(t.color)); o.set("fill", art::colorToJson(t.fill)); o.set("line", art::colorToJson(t.line));
    o.set("lineWidth", t.lineWidth);
    if (t.keepColor) o.set("keepColor", true);
    if (t.hasTail) o.set("tail", std::move(q));
    return o;
}
static Text textFromJson(const Json& j) {
    const auto list = [](const Json& a, size_t n) {
        const auto& v = a.items();
        if (v.size() != n) bad(tr("coordenadas de texto no válidas"));
        std::vector<double> o;
        for (const Json& x : v) { o.push_back(x.number()); if (!(std::fabs(o.back()) < 1e4)) bad(tr("texto fuera de rango")); }
        return o;
    };
    const auto b = list(j["box"], 4);
    if (!(b[2] >= 2 && b[3] >= 0)) bad(tr("caja de texto no válida"));
    Text t = Text::make(Balloon(word(kBalloons, j.string("balloon", "speech"))), {b[0], b[1], b[2], std::max(b[3], 1.0)});
    t.text = j.string("text", "");
    if (t.text.size() > 20000) bad(tr("texto demasiado largo"));
    t.font = j.string("font", t.font);
    t.size = ranged(j, "size", t.size, 1, 2000);
    t.spacing = ranged(j, "spacing", t.spacing, 0.3, 5);
    t.align = int(ranged(j, "align", t.align, 0, 2));
    t.upper = j.boolean("upper", t.upper);
    t.autoHeight = j.boolean("autoHeight", t.autoHeight);
    t.angle = ranged(j, "angle", 0, -360, 360);
    t.color = art::colorFromJson(j["color"], t.color);
    t.fill = art::colorFromJson(j["fill"], t.fill);
    t.line = art::colorFromJson(j["line"], t.line);
    t.lineWidth = ranged(j, "lineWidth", t.lineWidth, 0, 20);
    t.keepColor = j.boolean("keepColor", false);
    t.hasTail = !j["tail"].isNull();
    if (t.hasTail) { const auto q = list(j["tail"], 2); t.tail = {q[0], q[1]}; }
    return t;
}
constexpr const char* kStages[] = {"final", "guided", "sketch", "blocks"};
constexpr const char* kMethods[] = {"loomis", "reilly", "bridgman"};
static Json draftToJson(const Draft& d) {
    Json o = Json::object();
    o.set("stage", kStages[int(d.stage)]); o.set("method", kMethods[int(d.method)]);
    o.set("color", art::colorToJson(d.color)); o.set("width", d.width);
    if (d.step) o.set("step", true);
    return o;
}
static Draft draftFromJson(const Json& j) {
    Draft d;
    if (j.isNull()) return d;
    d.stage = Stage(word(kStages, j.string("stage", "final")));
    d.method = art::Method(word(kMethods, j.string("method", "loomis")));
    d.color = art::colorFromJson(j["color"], d.color);
    d.width = ranged(j, "width", d.width, 0.05, 5);
    d.step = j.boolean("step", false);
    return d;
}
constexpr const char* kEffects[] = {"none", "focus", "speed"};
static Json effectToJson(const Effect& e) {
    Json o = Json::object(), at = Json::array();
    at.push(e.x); at.push(e.y);
    o.set("type", kEffects[int(e.type)]);
    o.set("at", std::move(at));
    o.set("clear", e.clear); o.set("angle", e.angle); o.set("density", e.density); o.set("width", e.width);
    o.set("color", art::colorToJson(e.color));
    return o;
}
static Effect effectFromJson(const Json& j) {
    Effect e;
    if (j.isNull()) return e;
    e.type = Effect::Type(word(kEffects, j.string("type", "none")));
    if (!j["at"].isNull()) {
        const auto& a = j["at"].items();
        if (a.size() != 2) bad(tr("efecto de panel no válido"));
        e.x = std::clamp(a[0].number(), -2.0, 3.0); e.y = std::clamp(a[1].number(), -2.0, 3.0);
    }
    e.clear = ranged(j, "clear", e.clear, 0, 2);
    e.angle = ranged(j, "angle", e.angle, -360, 360);
    e.density = ranged(j, "density", e.density, 0, 1);
    e.width = ranged(j, "width", e.width, 0.05, 10);
    e.color = art::colorFromJson(j["color"], e.color);
    return e;
}
uint64_t sceneKey(const Comic& c, const Panel& p) {
    if (p.blank()) return 0;
    uint64_t h = 1469598103934665603ull;
    const auto add = [&](const std::string& s) { for (const char ch : s) { h ^= uint8_t(ch); h *= 1099511628211ull; } };
    art::Scene s = c.project.scenes.at(p.scene);
    for (const art::Node& n : c.project.scenes[p.scene].nodes()) if (n.unit) s.find(n.id)->unit = false;   // no cambia lo que se ve
    add(art::sceneToJson(s).dump());
    add(art::cameraToJson(p.camera).dump());
    return h ? h : 1;
}
bool needsReview(const Comic& c, const Panel& p) { return !p.sketch.empty() && p.sketch.seen != sceneKey(c, p); }
void addStroke(const Comic& c, Panel& p, size_t layer, Stroke s) {
    if (s.points.empty()) return;
    if (p.sketch.empty()) p.sketch.seen = sceneKey(c, p);
    if (p.sketch.height <= 0) p.sketch.height = p.box().h;
    p.sketch.layers.at(layer).strokes.push_back(std::make_shared<const Stroke>(std::move(s)));
}
void save(const Comic& c, const art::fs::path& file) {
    Json o = Json::object(), pages = Json::array();
    o.set("format", "comic");
    o.set("version", 1);
    o.set("page", formatToJson(c.format));
    o.set("style", c.style);
    for (const Page& pg : c.pages) {
        Json p = Json::object(), ps = Json::array();
        p.set("role", kRoles[int(pg.role)]);
        for (const Panel& q : pg.panels) {
            Json k = Json::object(), pts = Json::array(), b = Json::object(), t = Json::array();
            for (const Vec2& v : q.points) { pts.push(v.x); pts.push(v.y); }
            for (const double v : {q.target.x, q.target.y, q.target.z}) t.push(v);
            k.set("points", std::move(pts));
            if (q.ellipse) k.set("ellipse", true);
            b.set("visible", q.border.visible);
            b.set("line", kLines[int(q.border.line)]);
            b.set("width", q.border.width); b.set("corner", q.border.corner); b.set("feather", q.border.feather);
            b.set("color", art::colorToJson(q.border.color));
            k.set("border", std::move(b));
            if (!q.blank()) k.set("scene", q.scene);
            k.set("camera", art::cameraToJson(q.camera));
            k.set("target", std::move(t));
            if (!q.style.empty()) k.set("style", q.style);
            if (q.effect.type != Effect::Type::None) k.set("effect", effectToJson(q.effect));
            if (q.draft.usesGuides() || q.draft.step) k.set("draft", draftToJson(q.draft));
            if (!q.sketch.empty()) k.set("sketch", sketchToJson(q.sketch));
            ps.push(std::move(k));
        }
        Json ts = Json::array();
        for (const Text& t : pg.texts) ts.push(textToJson(t));
        p.set("panels", std::move(ps));
        p.set("texts", std::move(ts));
        if (!pg.pictures.empty()) {
            Json im = Json::array();
            for (const Picture& q : pg.pictures) {
                Json k = Json::object(), b = Json::array();
                for (const double v : {q.box.x, q.box.y, q.box.w, q.box.h}) b.push(v);
                k.set("file", q.asset); k.set("box", std::move(b));
                k.set("angle", q.angle); k.set("opacity", q.opacity);
                k.set("flip", q.flip); k.set("keepRatio", q.keepRatio); k.set("behind", q.behind);
                im.push(std::move(k));
            }
            p.set("pictures", std::move(im));
        }
        pages.push(std::move(p));
    }
    o.set("pages", std::move(pages));
    std::vector<art::ZipEntry> extra{{"comic.json", o.dump()}};
    for (const auto& [name, a] : c.assets) {  // solo las que se usan
        bool used = false;
        for (const Page& pg : c.pages) for (const Picture& q : pg.pictures) used |= q.asset == name;
        if (used) extra.push_back({name, a->bytes});
    }
    art::saveProject(c.project, file, extra);
}
int completeHair(Comic& c, const art::Library& lib) {
    const auto old = [](const Json& w) { const std::string p = w.string("pattern", ""); return (p == "pelo" || p == "rizo") && w["flow"].isNull(); };
    std::map<std::string, Json> known;                    // por nombre; solo se lee la biblioteca si hace falta
    std::map<const art::Body*, std::shared_ptr<const art::Body>> done;
    int count = 0;
    for (size_t i = 0; i < c.project.scenes.size(); ++i) {
        std::vector<art::Id> ids;
        for (const art::Node& n : c.project.scenes[i].nodes()) if (n.body && std::any_of(n.body->wear.begin(), n.body->wear.end(), old)) ids.push_back(n.id);
        for (const art::Id id : ids) {
            if (known.empty()) for (const std::string& ref : lib.list("clothes")) {
                Json j = lib.load(ref);
                if (!j["flow"].isNull()) known.emplace(j.string("name", ref), std::move(j));
            }
            art::Node* n = c.project.scenes[i].find(id);
            const std::shared_ptr<const art::Body> was = n->body;
            std::shared_ptr<const art::Body>& now = done[was.get()];
            if (!now) {
                auto b = std::make_shared<art::Body>(*was);
                for (Json& w : b->wear) {
                    if (!old(w)) continue;
                    const auto it = known.find(w.string("name", ""));
                    if (it == known.end()) continue;
                    for (const char* k : {"flow", "tie", "tail"}) if (!it->second[k].isNull()) w.set(k, it->second[k]);
                    ++count;
                }
                now = b;
            }
            n->body = now;
        }
    }
    return count;
}
Comic load(const art::fs::path& file) {
    std::vector<art::ZipEntry> all;
    Comic c;
    c.project = art::loadProject(file, &all);
    const auto e = std::find_if(all.begin(), all.end(), [](const art::ZipEntry& z) { return z.name == "comic.json"; });
    if (e == all.end()) bad(tr("el archivo no contiene un cómic"));
    const Json o = Json::parse(e->data);
    if (o.number("version", 0) > 1) bad(tr("creado con una versión más nueva del programa"));
    c.format = formatFromJson(o["page"]);
    c.style = o.string("style", c.style);
    for (const art::ZipEntry& z : all) {
        if (z.name.rfind("images/", 0) != 0) continue;
        auto a = std::make_shared<Asset>();
        a->image = art::decodeImage(z.data);
        a->bytes = z.data;
        c.assets[z.name] = std::move(a);
    }
    for (const Json& p : o["pages"].items()) {
        Page pg;
        pg.role = Role(word(kRoles, p.string("role", "inner")));
        for (const Json& k : p["panels"].items()) {
            Panel q;
            const auto& pts = k["points"].items();
            if (pts.size() < 6 || pts.size() % 2 || pts.size() > 2000) bad(tr("contorno de panel no válido"));
            for (size_t i = 0; i < pts.size(); i += 2) {
                q.points.push_back({pts[i].number(), pts[i + 1].number()});
                if (!(std::fabs(q.points.back().x) < 1e4 && std::fabs(q.points.back().y) < 1e4)) bad(tr("panel fuera de rango"));
            }
            const Rect b = q.box();
            if (!(b.w > 0.1 && b.h > 0.1)) bad(tr("panel sin superficie"));
            q.ellipse = k.boolean("ellipse", false);
            const Json& r = k["border"];
            q.border.visible = r.boolean("visible", true);
            q.border.line = LineType(word(kLines, r.string("line", "straight")));
            q.border.width = ranged(r, "width", 0.6, 0, 20);
            q.border.corner = ranged(r, "corner", 5, 0, 200);
            q.border.feather = ranged(r, "feather", 0, 0, 200);
            q.border.color = art::colorFromJson(r["color"], q.border.color);
            if (!k["scene"].isNull()) {
                const double s = k["scene"].number();
                if (!(s >= 0 && s < double(c.project.scenes.size())) || s != std::floor(s)) bad(tr("panel con una escena inexistente"));
                q.scene = uint32_t(s);
            }
            q.camera = art::cameraFromJson(k["camera"]);
            const auto& t = k["target"].items();
            if (t.size() != 3) bad(tr("cámara no válida"));
            q.target = {t[0].number(), t[1].number(), t[2].number()};
            q.style = k.string("style", "");
            q.effect = effectFromJson(k["effect"]);
            q.draft = draftFromJson(k["draft"]);
            q.sketch = sketchFromJson(k["sketch"]);
            pg.panels.push_back(std::move(q));
        }
        if (!p["texts"].isNull()) for (const Json& t : p["texts"].items()) pg.texts.push_back(textFromJson(t));
        if (!p["pictures"].isNull())
            for (const Json& k : p["pictures"].items()) {
                Picture q;
                q.asset = k["file"].string();
                if (!c.assets.count(q.asset)) bad(tr("falta una imagen dentro del archivo: ") + q.asset);
                const auto& b = k["box"].items();
                if (b.size() != 4) bad(tr("caja de imagen no válida"));
                q.box = {b[0].number(), b[1].number(), b[2].number(), b[3].number()};
                if (!(std::fabs(q.box.x) < 1e4 && std::fabs(q.box.y) < 1e4 && q.box.w > 0.1 && q.box.w < 1e4 && q.box.h > 0.1 && q.box.h < 1e4)) bad(tr("imagen fuera de rango"));
                q.angle = ranged(k, "angle", 0, -360, 360);
                q.opacity = ranged(k, "opacity", 1, 0, 1);
                q.flip = k.boolean("flip", false);
                q.keepRatio = k.boolean("keepRatio", true);
                q.behind = k.boolean("behind", false);
                pg.pictures.push_back(std::move(q));
            }
        c.pages.push_back(std::move(pg));
    }
    if (c.pages.empty()) bad(tr("no tiene páginas"));
    return c;
}
Comic fromRecipe(const art::Library& lib, const Json& j, const art::FontBook& fonts) {
    Comic c = Comic::create(formatFromJson(j["page"]));
    c.project.title = j.string("title", "");
    c.project.author = j.string("author", "");
    c.style = j.string("style", c.style);
    c.project.scenes.clear();
    for (const Json& s : j["scenes"].items()) {
        c.project.scenes.push_back(lib.buildScene(s));
        // "hold": "Ana" pone el elemento en la mano de Ana ("hand": "izq" para la izquierda).
        art::Scene& made = c.project.scenes.back();
        for (const Json& i : s["instances"].items())
            if (!i["hold"].isNull()) {
                const art::Id what = made.findByName(i.string("name", "")), who = made.findByName(i["hold"].string());
                if (!what || !who) bad(tr("no existe ") + i["hold"].string());
                placeInHand(made, what, who, i.string("hand", "der") != "izq");
            }
    }
    if (c.project.scenes.empty()) bad(tr("la receta no tiene escenas"));
    // Cada panel usa una cámara de su escena, que mira a "distance" metros, o la
    // suya propia con "eye", "target" y "fovDeg".
    const auto view = [&](Panel& p, const Json& v) {
        const size_t s = size_t(ranged(v, "scene", 0, 0, double(c.project.scenes.size() - 1)));
        p.scene = uint32_t(s);
        p.style = v.string("style", "");
        p.effect = effectFromJson(v["effect"]);
        p.draft = draftFromJson(v["draft"]);
        p.sketch = sketchFromJson(v["sketch"]);
        if (!v["points"].isNull()) {  // contorno propio, en mm de página: [x, y, x, y, ...]
            const auto& a = v["points"].items();
            if (a.size() < 6 || a.size() % 2) bad(tr("contorno de panel no válido"));
            p.points.clear();
            for (size_t i = 0; i < a.size(); i += 2) p.points.push_back({a[i].number(), a[i + 1].number()});
        }
        p.border.line = LineType(word(kLines, v.string("line", "straight")));
        p.border.feather = ranged(v, "feather", 0, 0, 200);
        if (!v["eye"].isNull()) {  // cámara propia del panel
            p.camera = art::cameraFromJson(v);
            const auto& t = v["target"].items();
            p.target = {t[0].number(), t[1].number(), t[2].number()};
            return;
        }
        const auto& cams = c.project.scenes[s].cameras;
        if (cams.empty()) return;
        p.camera = cams[size_t(ranged(v, "camera", 0, 0, double(cams.size() - 1)))];
        p.target = p.camera.pose.pos + p.camera.pose.rot.rotate({0, 0, -ranged(v, "distance", 8, 0.1, 1000)});
    };
    const auto write = [&](Page& pg, const Json& from) {
        if (from.isNull() || from["texts"].isNull()) return;
        for (const Json& t : from["texts"].items()) { pg.texts.push_back(textFromJson(t)); pg.texts.back().fit(fonts); }
    };
    for (Page& pg : c.pages) for (Panel& p : pg.panels) view(p, Json::object());
    for (const auto& [name, pg] : {std::pair{"cover", &c.pages.front()}, std::pair{"back", &c.pages.back()}}) {
        const Json& k = j[name];
        if (k.isNull()) continue;
        if (!k["panel"].isNull()) { view(pg->panels[0], k["panel"]); }
        write(*pg, k);
    }
    if (j["pages"].isNull()) return c;
    c.removePage(1);
    for (const Json& p : j["pages"].items()) {
        const size_t at = c.addPage(1, 1);
        std::vector<Merge> m;
        if (!p["merge"].isNull())
            for (const Json& q : p["merge"].items()) {
                const auto& a = q.items();
                if (a.size() != 4) bad(tr("un grupo de celdas necesita 4 números"));
                m.push_back({int(a[0].number()), int(a[1].number()), int(a[2].number()), int(a[3].number())});
            }
        c.applyGrid(at, c.grid(int(p.number("rows", 1)), int(p.number("cols", 1)), m));
        auto& ps = c.pages[at].panels;
        const auto& views = p["panels"].items();
        for (size_t i = 0; i < std::min(ps.size(), views.size()); ++i) view(ps[i], views[i]);
        write(c.pages[at], p);
    }
    return c;
}

// Altura de lo que hay bajo el punto que mira la cámara: suelo, tejado, mesa...
static double groundAt(const art::Scene& s, const Panel& view) {
    art::Scene w = s;
    for (const art::Node& n : s.nodes()) {
        if (n.body || n.jointed) w.find(n.id)->visible = false;
        if (n.building && n.building->kind == "terreno") w.find(n.id)->locked = false;      // el ratón no lo elige, pero sostiene
    }
    art::Camera down;
    down.ortho = true;
    down.orthoHeight = 1;
    down.pose = art::Camera::lookAt(view.target + art::Vec3{0, 0, 0.1}, view.target, {0, 1, 0});
    const art::Hit h = art::pick(w, down, 100, 100, 50, 50);
    return h.node ? std::min(h.point.z, view.target.z) : 0;
}
// Aparta un elemento recién añadido para que no atraviese a los demás.
static void settle(art::Scene& s, art::Id id, const Panel& view) {
    using art::Vec3;
    std::vector<std::pair<Vec3, Vec3>> taken;
    const auto isRoom = [&](art::Id q) { const art::Node* n = s.find(q); return n && n->building && n->building->kind == "habitacion"; };
    for (const art::Node& n : s.nodes()) {
        Vec3 lo, hi;
        if (isRoom(n.id)) continue;                           // dentro de una habitación estorban sus muebles, no ella
        if (n.unit && n.parent && isRoom(s.unitOf(n.parent)) && n.id != id && s.bounds(n.id, lo, hi) && hi.z - lo.z > 0.2 && lo.z < 1.5) taken.push_back({lo, hi});
        if (!n.parent && n.id != id && s.bounds(n.id, lo, hi) && hi.z - lo.z > 0.2 && !(hi.z - lo.z < 1 && std::min(hi.x - lo.x, hi.y - lo.y) > 6)) taken.push_back({lo, hi});  // los suelos no estorban
    }
    const Vec3 t = view.target;
    Vec3 lo, hi;
    if (!s.bounds(id, lo, hi) || hi.z - lo.z <= 0.2) return;
    // Lo pequeño se acerca a la cámara y lo grande (casas) se aleja de ella.
    Vec3 d = view.camera.pose.pos - t;
    d.z = 0;
    const double reach = art::length(d);
    d = reach > 0.5 ? d * (1 / reach) : Vec3{0, -1, 0};
    const bool big = std::max(hi.x - lo.x, hi.y - lo.y) > 2.5;
    const auto free = [&](const Vec3& m) {
        return std::none_of(taken.begin(), taken.end(), [&](const auto& b) {
            return lo.x + m.x < b.second.x + 0.1 && hi.x + m.x > b.first.x - 0.1 && lo.y + m.y < b.second.y + 0.1 && hi.y + m.y > b.first.y - 0.1;
        });
    };
    const Vec3 side{-d.y, d.x, 0};
    const double limit = big ? 40 : std::max(reach * 0.65, 1.0);
    for (double a = 0; a <= limit; a += 0.25)
        for (const double b : {0.0, 0.7, -0.7, 1.4, -1.4, 2.1, -2.1}) {
            const Vec3 m = d * (big ? -a : a) + side * b;
            if (!free(m)) continue;
            s.find(id)->local.pos = s.find(id)->local.pos + m;
            return;
        }
}
int Comic::setStage(Stage stage) {
    int n = 0;
    for (Page& pg : pages) for (Panel& p : pg.panels)
        if (!p.blank() && !p.draft.step && p.draft.stage != stage) { p.draft.stage = stage; ++n; }
    return n;
}
int Comic::finish() { return setStage(Stage::Final); }
size_t Comic::addProcessPage(size_t page, size_t panel) {
    const Panel from = pages.at(page).panels.at(panel);
    if (from.blank()) bad(tr("el panel está en blanco: elige antes una escena"));
    const Rect b = from.box();
    // Cuatro pasos en la disposición que deje los paneles más parecidos al original.
    std::vector<Rect> best;
    double off = 1e9;
    for (const auto& [r, c] : {std::pair{2, 2}, std::pair{4, 1}, std::pair{1, 4}}) {
        const auto cells = grid(r, c);
        const double k = cells[0].w * b.h / (cells[0].h * b.w), e = k > 1 ? k : 1 / k;
        if (e < off) { off = e; best = cells; }
    }
    const size_t at = addPage(1, 1);
    pages[at].panels.clear();
    const Stage steps[4] = {Stage::Blocks, Stage::Sketch, Stage::Final, Stage::Final};
    const char* titles[4] = {"1. Construcción", "2. Boceto", "3. Línea", "4. Versión definitiva"};
    for (size_t i = 0; i < 4; ++i) {
        Panel p = from;
        p.points = Panel::rectangle(best[i]).points;
        p.ellipse = false;
        p.draft.stage = steps[i];
        p.draft.step = true;
        if (i < 3) p.effect.type = Effect::Type::None;
        if (i == 2) p.style = "tinta";
        // La misma vista, sin cortar por los lados si el panel es más estrecho.
        const double narrow = (b.w / b.h) / (best[i].w / best[i].h);
        if (narrow > 1 && !p.camera.ortho) {
            const auto [s, c] = art::det::sincos(p.camera.fovY / 2);
            p.camera.fovY = std::min(2 * art::det::atan2(s * narrow, c), 2.6);
        } else if (narrow > 1) p.camera.orthoHeight *= narrow;
        if (!p.sketch.empty()) {                     // el retoque encoge con la escena y ya está revisado
            if (narrow > 1) p.sketch.height *= narrow;
            p.sketch.seen = needsReview(*this, from) ? 0 : sceneKey(*this, p);
        }
        pages[at].panels.push_back(std::move(p));
        Text t = Text::make(Balloon::Caption, {best[i].x + 3, best[i].y + 3, 44, 5});
        t.text = art::tr(titles[i]);
        pages[at].texts.push_back(std::move(t));
    }
    return at;
}
std::vector<Comic::Person> Comic::people() const {
    std::vector<Person> out;
    for (const art::Scene& s : project.scenes) {
        std::vector<std::string> here;
        for (const art::Node& n : s.nodes()) {
            if (!n.body || n.person.empty()) continue;
            auto p = std::find_if(out.begin(), out.end(), [&](const Person& q) { return q.key == n.person; });
            if (p == out.end()) { out.push_back({n.person, n.name, n.body, 0}); p = out.end() - 1; }
            if (std::find(here.begin(), here.end(), n.person) == here.end()) { ++p->scenes; here.push_back(n.person); }
        }
    }
    return out;
}
void Comic::changePerson(const std::string& key, const art::Body& body) {
    for (art::Scene& s : project.scenes) {
        std::vector<art::Id> all;
        for (const art::Node& n : s.nodes()) if (n.body && n.person == key) all.push_back(n.id);
        for (const art::Id id : all) art::setBody(s, id, body);
    }
}
void Comic::splitPerson(uint32_t scene, art::Id root) {
    art::Node* n = project.scenes.at(scene).find(root);
    if (!n || !n->body) bad(tr("ese elemento no es un personaje editable"));
    const std::vector<Person> all = people();
    const std::string base = n->person.substr(0, n->person.find('#'));
    for (int k = 2;; ++k) {
        const std::string key = base + "#" + std::to_string(k);
        if (std::any_of(all.begin(), all.end(), [&](const Person& p) { return p.key == key; })) continue;
        n->person = key;
        n->name += " " + std::to_string(k);
        return;
    }
}
art::Id Comic::placePerson(const std::string& key, uint32_t scene, const Panel& view) {
    for (const Person& p : people()) {
        if (p.key != key) continue;
        const std::shared_ptr<const art::Body> body = p.body;
        art::Scene& s = project.scenes.at(scene);
        const art::Vec3 t = view.target;
        art::Node root;
        root.name = p.name; root.person = key; root.rig = "humano"; root.jointed = true;
        root.local.pos = {t.x, t.y, groundAt(s, view)};
        root.face = std::make_shared<const art::Face>();
        const art::Id id = s.add(std::move(root));
        art::setBody(s, id, *body);
        settle(s, id, view);
        return id;
    }
    bad(tr("ese personaje ya no está en el cómic"));
}
// Deja un elemento recién puesto donde le toca, según lo que sea.
static void putDown(art::Scene& s, art::Id id, const Panel& view, bool air) {
    const art::Vec3 t = view.target;
    art::Node& n = *s.find(id);
    if (air) {                                      // chispas, estelas: por delante de lo que se mira
        const art::Vec3 d = view.camera.pose.pos - t;
        n.local.pos = t + d * (std::min(0.5, art::length(d) * 0.3) / std::max(art::length(d), 1e-9));
        return;
    }
    if (n.building && n.building->kind == "terreno") { n.local.pos = {}; return; }
    size_t roots = 0;
    for (const art::Node& q : std::as_const(s).nodes()) roots += !q.parent;
    if (n.building && n.building->kind == "habitacion") { s.find(id)->local.pos = {t.x, t.y, roots == 1 ? 0.0 : 0.012}; return; }   // el suelo, un dedo por encima del que hubiera
    s.find(id)->visible = false;                    // no se apoya en sí mismo
    const double ground = groundAt(s, view);
    s.find(id)->visible = true;
    s.find(id)->local.pos = {t.x, t.y, ground};
    settle(s, id, view);
}
art::Id adopt(Comic& c, uint32_t scene, const Panel& view, const art::Scene& from, art::Id root, bool air, const Spot* where) {
    if (!from.find(root)) bad(tr("no hay nada que añadir"));
    const std::vector<Comic::Person> before = c.people();
    art::Scene& s = c.project.scenes.at(scene);
    if (const art::Node* n = from.find(root); n->building && n->building->kind == "terreno")       // uno por escena, en lugar del suelo que hubiera
        return applyTerrain(s, n->building->land ? *n->building->land : art::Terrain{}, true, n->name);
    const art::Id id = s.copySubtree(from, root, 0);
    if (where && !air) {
        Panel there = view;
        there.target = {where->at.x, where->at.y, std::max(view.target.z, 0.0)};
        art::Scene floor = s;                        // sobre el suelo, no sobre el tejado o el coche que hubiera debajo
        const art::Plan plan = art::planOf(s);
        for (const art::PlanGroup& g : plan.groups)
            if (g.node == id || !(g.floor || g.kind == art::PlanGroup::Kind::Ground || g.kind == art::PlanGroup::Kind::Room)) if (art::Node* n = floor.find(g.node)) n->visible = false;
        const bool room = s.find(id)->building && s.find(id)->building->kind == "habitacion";
        art::Node& n = *s.find(id);
        n.local.pos = {where->at.x, where->at.y, groundAt(floor, there) + (room ? 0.012 : 0)};
        n.local.rot = (art::Quat::axisAngle({0, 0, 1}, art::rad(where->turn)) * n.local.rot).normalized();
    } else putDown(s, id, view, air);
    const art::Node* n = std::as_const(s).find(id);
    if (n->body)
        for (const Comic::Person& p : before)
            if (p.key == n->person && p.body != n->body && p.body->toJson().dump() != n->body->toJson().dump()) { c.splitPerson(scene, id); break; }
    return id;
}
static art::Id place(const art::Library& lib, art::Scene& s, const std::string& ref, const Panel& view) {
    if (lib.load(ref).boolean("air", false)) {      // chispas, estelas: en el aire, por delante de lo que se mira
        const art::Vec3 d = view.camera.pose.pos - view.target;
        return lib.instantiate(s, ref, "", {{}, view.target + d * (std::min(0.5, art::length(d) * 0.3) / std::max(art::length(d), 1e-9))});
    }
    const art::Json what = lib.load(ref);
    if (!what["building"].isNull() && what["building"].string("kind", "") == "habitacion")    // el suelo, un dedo por encima del que hubiera
        return lib.instantiate(s, ref, "", {{}, {view.target.x, view.target.y, s.nodes().empty() ? 0.0 : 0.012}});
    const art::Id id = lib.instantiate(s, ref, "", {{}, {view.target.x, view.target.y, groundAt(s, view)}});
    settle(s, id, view);
    return id;
}
art::Id placeAsset(const art::Library& lib, art::Scene& s, const std::string& ref, const Panel& view) {
    const art::Id id = place(lib, s, ref, view);
    if (art::Node* n = s.find(id)) n->name = tr(n->name);
    return id;
}

bool frameRoom(const art::Scene& s, art::Id id, Panel& view) {
    const art::Node* n = s.find(id);
    if (!n || !n->building || n->building->kind != "habitacion" || view.camera.ortho) return false;
    const double w = n->building->get("ancho") * n->size, d = n->building->get("fondo") * n->size, h = n->building->get("alto") * n->size;
    const Rect b = view.box();
    view.camera.fovY = art::rad(42);
    const auto [sn, cs] = art::det::sincos(view.camera.fovY / 2);
    const double t = sn / cs, away = std::max(w * 0.35 / (t * std::max(b.w / std::max(b.h, 1e-6), 0.2)), h * 0.47 / t) + d * 0.12;
    const art::Mat4 at = s.worldMatrix(id);
    view.target = at.point({0, 0, h * 0.42});
    view.camera.pose = art::Camera::lookAt(at.point({w * 0.08, -d / 2 - away, h * 0.60}), view.target);
    return true;
}
void placeInHand(art::Scene& s, art::Id unit, art::Id person, bool right) {
    using art::Vec3;
    const art::Id hand = s.findPart(right ? "mano_der" : "mano_izq", person);
    if (!hand || s.isAncestor(unit, hand)) bad(tr("no se puede poner en esa mano"));
    Vec3 lo, hi;
    s.reparent(unit, 0);
    s.find(unit)->local.rot = {};
    const bool any = s.bounds(unit, lo, hi);
    const Vec3 d = hi - lo;
    const bool pole = any && d.z > 0.4 && d.z > 2.5 * std::min(d.x, d.y);
    s.attach(unit, hand);
    art::Node& n = *s.find(unit);
    n.local.pos = {right ? 0.032 : -0.032, 0, 0.08};      // centro de la palma
    // Una pieza vacía "recto" marca por dónde se coge lo que debe quedar derecho (una caja, un paraguas):
    // su giro es el del objeto respecto a la persona, sin contar cómo esté girada la mano. "recto_izq", para la izquierda.
    art::Id upright = right ? 0 : s.findPart("recto_izq", unit);
    if (!upright) upright = s.findPart("recto", unit);
    if (upright) {
        const art::Mat4 toHand = s.worldMatrix(hand).rigidInverse(), hold = s.worldMatrix(unit).rigidInverse() * s.worldMatrix(upright);
        const art::Quat turn = (art::Quat::fromMatrix(toHand) * art::Quat::fromMatrix(s.worldMatrix(person)) * art::Quat::fromMatrix(hold)).normalized();
        n.local = {turn, n.local.pos - turn.rotate(hold.translation())};
        return;
    }
    // Un objeto puede decir por dónde se coge con una pieza vacía llamada "agarre":
    // su eje Z sale por el pulgar y su eje -Y sigue los dedos. "agarre_izq", si la mano izquierda es distinta.
    art::Id hold = right ? 0 : s.findPart("agarre_izq", unit);
    if (!hold) hold = s.findPart("agarre", unit);
    if (hold) {
        const art::Pose palm{art::Quat::euler(art::rad(-90), 0, 0), n.local.pos};
        const art::Mat4 grip = s.worldMatrix(unit).rigidInverse() * s.worldMatrix(hold);
        const art::Mat4 at = palm.matrix() * grip.rigidInverse();
        n.local = {art::Quat::fromMatrix(at).normalized(), at.translation()};
    } else if (pole) n.local.rot = art::Quat::euler(art::rad(-90), 0, 0);
}
void History::push(const Comic& before) {
    undo_.push_back(std::make_shared<const Comic>(before));
    if (undo_.size() > 100) undo_.erase(undo_.begin());
    redo_.clear();
}
bool History::undo(Comic& c) {
    if (undo_.empty()) return false;
    redo_.push_back(std::make_shared<const Comic>(std::move(c)));
    c = *undo_.back();
    undo_.pop_back();
    return true;
}
bool History::redo(Comic& c) {
    if (redo_.empty()) return false;
    undo_.push_back(std::make_shared<const Comic>(std::move(c)));
    c = *redo_.back();
    redo_.pop_back();
    return true;
}
}  // namespace comic
