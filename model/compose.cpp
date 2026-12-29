#include "artcore/i18n.hpp"
#include "compose.hpp"
#include <algorithm>
#include <cstring>
#include <iterator>
#include <stdexcept>
using art::tr;
namespace comic {
namespace {
double len(Vec2 a, Vec2 b) { const double x = a.x - b.x, y = a.y - b.y; return std::sqrt(x * x + y * y); }
int px(double v) { return int(std::floor(v + 0.5)); }
const art::Style& styleOf(const Comic& c, const Panel& p, const StyleMap& styles) {
    auto st = styles.find(p.style.empty() ? c.style : p.style);
    if (st == styles.end()) st = styles.find("linea-clara");
    if (st == styles.end()) st = styles.begin();
    return st->second;
}
double penWobble(double x, double y) { return 1 + 0.35 * art::smoothNoise(x / 3, y / 3); }  // trazo natural del borde
}  // namespace

Resources loadResources(const art::fs::path& library) {
    const art::Library lib(library);
    Resources r;
    StyleMap& m = r.styles;
    for (const std::string& ref : lib.list("styles")) m[ref.substr(7)] = art::Style::fromJson(lib.load(ref));
    if (m.empty()) throw std::runtime_error(tr("no se encuentran los estilos de la biblioteca"));
    r.rigs = lib.loadRigs();
    r.fonts = std::make_shared<art::FontBook>();
    if (!r.fonts->addFolder(library / "fonts")) throw std::runtime_error(tr("no se encuentran las fuentes de la biblioteca"));
    return r;
}
std::vector<Vec2> outline(const Panel& p) {
    std::vector<Vec2> out;
    if (p.ellipse) {
        const Rect b = p.box();
        for (int i = 0; i < 128; ++i) {
            const auto [s, c] = art::det::sincos(2 * art::kPi * i / 128);
            out.push_back({b.x + b.w * (0.5 + 0.5 * c), b.y + b.h * (0.5 + 0.5 * s)});
        }
    } else if (p.border.line == LineType::Curved) {
        // Cada esquina se sustituye por una parábola tangente a los dos lados.
        const size_t n = p.points.size();
        for (size_t i = 0; i < n; ++i) {
            const Vec2 v = p.points[i], a = p.points[(i + n - 1) % n], b = p.points[(i + 1) % n];
            const double la = std::max(len(v, a), 1e-9), lb = std::max(len(v, b), 1e-9), t = std::min({p.border.corner, la / 2, lb / 2});
            const Vec2 s{v.x + (a.x - v.x) * t / la, v.y + (a.y - v.y) * t / la}, e{v.x + (b.x - v.x) * t / lb, v.y + (b.y - v.y) * t / lb};
            for (int k = 0; k <= 10; ++k) {
                const double u = k / 10.0, w = 1 - u;
                out.push_back({w * w * s.x + 2 * u * w * v.x + u * u * e.x, w * w * s.y + 2 * u * w * v.y + u * u * e.y});
            }
        }
    } else out = p.points;
    if (p.border.line != LineType::Natural) return out;
    std::vector<Vec2> hand;
    for (size_t i = 0; i < out.size(); ++i) {
        const Vec2 a = out[i], b = out[(i + 1) % out.size()];
        const int n = std::max(1, int(len(a, b) / 1.5));
        for (int k = 0; k < n; ++k) {
            const double t = double(k) / n, x = a.x + (b.x - a.x) * t, y = a.y + (b.y - a.y) * t;
            hand.push_back({x + 0.5 * art::smoothNoise(x / 9, y / 9 + 100), y + 0.5 * art::smoothNoise(x / 9 + 200, y / 9)});
        }
    }
    return hand;
}
// Escena y estilo que corresponden a la fase del panel.
struct View { art::Scene scene; const art::Scene* s; art::Style style; };
static View stageView(const Comic& c, const Panel& p, const StyleMap& styles) {
    View v{{}, &c.project.scenes.at(p.scene), styleOf(c, p, styles)};
    if (p.draft.stage == Stage::Sketch || p.draft.stage == Stage::Blocks) {
        art::Style pencil;
        pencil.name = tr("Lápiz");
        pencil.tone = art::Tone::None;
        const bool whole = p.draft.stage == Stage::Sketch;
        pencil.lineMm = whole ? 0.32 : 0.2;
        pencil.lineWobble = 0.7;
        pencil.ink = whole ? art::Color{92, 88, 94} : art::Color{176, 172, 176};
        pencil.paper = {252, 249, 242};
        pencil.texture = false;
        v.style = pencil;
        if (!whole) { v.scene = art::withoutCharacters(*v.s); v.s = nullptr; }
    }
    return v;
}
art::Color toGray(art::Color k) {
    const auto g = uint8_t(k.r * 0.299 + k.g * 0.587 + k.b * 0.114 + 0.5);
    return {g, g, g};
}
bool monochrome(const Comic& c, const Panel& p, const StyleMap& styles) {
    if (p.blank()) return false;
    if (p.draft.stage == Stage::Sketch || p.draft.stage == Stage::Blocks) return true;
    const art::Style& s = styleOf(c, p, styles);
    return !(s.color && s.tone == art::Tone::Cel) || s.drawing == art::Drawing::Pen;
}
bool shown(const Panel& p, const Layer& l) {
    return l.visible && (l.drafts || p.blank() || p.draft.stage == Stage::Final || p.draft.stage == Stage::Guided);
}
const art::Image* RenderCache::find(uint64_t key) {
    for (size_t i = 0; i < items_.size(); ++i)
        if (items_[i].key == key) {
            std::rotate(items_.begin() + long(i), items_.begin() + long(i) + 1, items_.end());
            ++hits;
            return &items_.back().im;
        }
    return nullptr;
}
uint64_t RenderCache::sceneKey(const art::Scene& s) {
    const auto hash = [](const art::Scene& q) {
        uint64_t h = 1469598103934665603ull;
        for (const char ch : art::sceneToJson(q).dump()) { h ^= uint8_t(ch); h *= 1099511628211ull; }
        return h;
    };
    // Mientras se guarda la copia, unos elementos compartidos no pueden cambiar.
    uint64_t nodes = 0;
    bool known = false;
    for (const auto& [q, key] : scenes_) if (&q.nodes() == &s.nodes()) { nodes = key; known = true; }
    if (!known) {
        nodes = hash(s);
        if (scenes_.size() >= 12) scenes_.erase(scenes_.begin());
        scenes_.push_back({s, nodes});
    }
    art::Scene rest;                            // lo demás: luces, cielo, tiempo...
    rest.name = s.name; rest.cameras = s.cameras; rest.lights = s.lights; rest.skyTop = s.skyTop; rest.skyBottom = s.skyBottom; rest.weather = s.weather; rest.lamps = s.lamps; rest.loose = s.loose;
    return (nodes * 1099511628211ull) ^ hash(rest);
}
void RenderCache::put(uint64_t key, art::Image im) {
    used_ += im.rgb.size();
    items_.push_back({key, std::move(im)});
    while (used_ > max_ && items_.size() > 1) { used_ -= items_.front().im.rgb.size(); items_.erase(items_.begin()); }
}
namespace {
struct Limits { double x0 = 1e30, y0 = 1e30, x1 = -1e30, y1 = -1e30; };
Limits limits(const Shape& s) {
    Limits b;
    for (const auto& l : s.lines) for (const Vec2& v : l) { b.x0 = std::min(b.x0, v.x); b.y0 = std::min(b.y0, v.y); b.x1 = std::max(b.x1, v.x); b.y1 = std::max(b.y1, v.y); }
    return b;
}
// Trazos visibles del dibujo a mano, cada uno con las gomas que le pasan por encima.
struct Mark { Shape shape; double opacity; std::vector<std::shared_ptr<const Shape>> erased; };
using Rubbed = std::map<const Shape*, Coverage>;    // cada goma se calcula una vez aunque borre muchos trazos
std::vector<Mark> marks(const Panel& p, bool gray) {
    std::vector<Mark> out;
    const Placement at = placement(p.sketch, p.box());
    for (const Layer& l : p.sketch.layers) {
        if (!shown(p, l)) continue;
        const size_t first = out.size();
        std::vector<Limits> box;
        for (const auto& s : l.strokes) {
            Shape shape = strokeShape(*s, at);
            const Limits b = limits(shape);
            if (s->kind == Stroke::Kind::Erase) {
                const auto rub = std::make_shared<const Shape>(std::move(shape));
                for (size_t i = first; i < out.size(); ++i) {
                    const Limits& q = box[i - first];
                    if (q.x0 < b.x1 && b.x0 < q.x1 && q.y0 < b.y1 && b.y0 < q.y1) out[i].erased.push_back(rub);
                }
                continue;
            }
            if (gray) shape.color = toGray(shape.color);
            box.push_back(b);
            out.push_back({std::move(shape), s->opacity, {}});
        }
    }
    return out;
}
Coverage markCover(const Mark& m, double k, double ox, double oy, int w, int h, Rubbed& done) {
    Coverage c = coverage(m.shape, k, ox, oy, w, h);
    for (const auto& e : m.erased) {
        auto at = done.find(e.get());
        if (at == done.end()) at = done.emplace(e.get(), coverage(*e, k, ox, oy, w, h)).first;
        const Coverage& g = at->second;
        for (int y = std::max(c.y, g.y); y < std::min(c.y + c.h, g.y + g.h); ++y)
            for (int x = std::max(c.x, g.x); x < std::min(c.x + c.w, g.x + g.w); ++x)
                c.a[size_t(y - c.y) * size_t(c.w) + size_t(x - c.x)] *= 1 - g.a[size_t(y - g.y) * size_t(g.w) + size_t(x - g.x)];
    }
    return c;
}
// Panel visible bajo un punto.
const Panel* panelAt(const Page& pg, Vec2 q) {
    for (size_t i = pg.panels.size(); i-- > 0;) if (pg.panels[i].contains(q)) return &pg.panels[i];
    return nullptr;
}
// Formas de un texto, en gris si está sobre un panel en blanco y negro o si toda la página lo es.
std::vector<Shape> pageText(const Comic& c, const Page& pg, const Text& t, const Resources& res) {
    std::vector<Shape> out = textShapes(t, *res.fonts);
    if (t.keepColor) return out;
    bool gray = false;
    if (const Panel* p = panelAt(pg, {t.box.x + t.box.w / 2, t.box.y + t.box.h / 2})) gray = monochrome(c, *p, res.styles);
    else {
        int drawn = 0, plain = 0;
        for (const Panel& q : pg.panels) if (!q.blank()) { ++drawn; plain += monochrome(c, q, res.styles); }
        gray = drawn && plain == drawn;
    }
    if (gray) for (Shape& s : out) s.color = toGray(s.color);
    return out;
}
uint64_t mixKey(uint64_t h, double v) {
    uint64_t b;
    std::memcpy(&b, &v, sizeof b);
    for (int i = 0; i < 8; ++i) { h ^= (b >> (8 * i)) & 255; h *= 1099511628211ull; }
    return h;
}
}  // namespace
std::vector<Shape> guideShapes(const Comic& c, const Panel& p) {
    std::vector<Shape> out;
    if (p.blank() || !p.draft.usesGuides()) return out;
    const art::Scene& s = c.project.scenes.at(p.scene);
    const std::vector<art::GuideLine> lines = art::constructionLines(s, p.draft.method, p.camera);
    const Rect r = p.box();
    const int w = 10000, h = std::max(1, int(10000 * r.h / r.w + 0.5));     // resolución de cálculo
    const double k = r.w / w;
    const bool sketch = p.draft.stage != Stage::Guided, light = p.draft.stage == Stage::Sketch;
    struct Dot { Vec2 at; bool front, ok; };
    std::vector<std::pair<art::Vec3, art::Id>> ask;
    for (const art::GuideLine& l : lines) for (const art::GuidePoint& q : l.points) ask.push_back({q.p, l.character});
    const std::vector<char> seen = art::pointsSeen(s, p.camera, ask);
    size_t n = 0;
    int stroke = 0;
    std::vector<Shape> under;
    for (const art::GuideLine& l : lines) {
        std::vector<Dot> dots;
        for (const art::GuidePoint& q : l.points) {
            const art::Vec3 e = art::projectPoint(p.camera, w, h, q.p);
            const art::Vec3 to = p.camera.ortho ? p.camera.pose.rot.rotate({0, 0, 1}) : p.camera.pose.pos - q.p;
            const bool flat = art::length(q.n1) < 0.5;
            // Junto a la cámara la proyección se dispara: ahí no se dibuja.
            const bool nearby = (e.z > p.camera.nearZ || p.camera.ortho) && std::fabs(e.x) < 20.0 * w && std::fabs(e.y) < 20.0 * w;
            dots.push_back({nearby ? Vec2{r.x + e.x * k, r.y + e.y * k} : Vec2{}, flat || art::dot(q.n1, to) > 0 || art::dot(q.n2, to) > 0, nearby && seen[n]});
            ++n;
        }
        // Tramos seguidos de la misma clase: delante, firme; detrás, tenue.
        for (size_t i = 0; i + 1 < dots.size();) {
            if (!dots[i].ok || !dots[i + 1].ok) { ++i; continue; }
            const bool front = dots[i].front && dots[i + 1].front;
            std::vector<Vec2> run{dots[i].at};
            size_t j = i;
            while (j + 1 < dots.size() && dots[j].ok && dots[j + 1].ok && (dots[j].front && dots[j + 1].front) == front) run.push_back(dots[++j].at);
            i = j;
            const double weight = (front ? 1 : 0.42) * (0.45 + 0.55 * l.weight);
            // En el boceto la construcción queda por debajo del dibujo: más clara y fina.
            const double pale = (front ? 0 : 0.55) + (light ? 0.35 * (front ? 1 : 0.5) : 0);
            const auto fade = [&](uint8_t v) { return uint8_t(v + (235 - v) * pale); };
            const art::Color ink{fade(p.draft.color.r), fade(p.draft.color.g), fade(p.draft.color.b)};
            for (int pass = 0; pass < (sketch && front && l.weight > 0.7 ? 2 : 1); ++pass) {   // a lápiz se repasa
                ++stroke;
                Shape t;
                t.color = ink; t.stroke = p.draft.width * weight * (pass ? 0.6 : 1) * (light ? 0.7 : 1); t.closed = false;
                std::vector<Vec2> path = run;
                if (sketch) {
                    std::vector<Vec2> fine;                                   // puntos seguidos para que tiemble la mano
                    for (size_t q = 0; q + 1 < run.size(); ++q) {
                        const int parts = std::max(1, int(len(run[q], run[q + 1]) / 1.2));
                        for (int m = 0; m < parts; ++m) fine.push_back({run[q].x + (run[q + 1].x - run[q].x) * m / parts, run[q].y + (run[q + 1].y - run[q].y) * m / parts});
                    }
                    fine.push_back(run.back());
                    const double shake = std::min(0.32, 0.004 * std::min(r.w, r.h)) * (pass ? 1.6 : 1);
                    for (Vec2& v : fine) {
                        const double a = v.x / 7 + stroke * 3.7, b = v.y / 7 + pass * 11.3;
                        v = {v.x + shake * art::smoothNoise(a, b), v.y + shake * art::smoothNoise(a + 40, b + 17)};
                    }
                    path = std::move(fine);
                }
                if (!sketch && front) {                          // filo claro para que se lea sobre cualquier color
                    Shape halo = t;
                    halo.color = {255, 255, 255}; halo.stroke = t.stroke * 2;
                    halo.lines.push_back(path);
                    under.push_back(std::move(halo));
                }
                t.lines.push_back(std::move(path));
                out.push_back(std::move(t));
            }
        }
    }
    under.insert(under.end(), std::make_move_iterator(out.begin()), std::make_move_iterator(out.end()));
    return under;
}
std::vector<Shape> effectShapes(const Panel& p) {
    std::vector<Shape> out;
    const Effect& e = p.effect;
    if (e.type == Effect::Type::None) return out;
    const Rect r = p.box();
    const auto dice = [](int i, int k) { return 0.5 + 0.5 * art::smoothNoise(i * 7 + k, i * 13 + 31 * k); };  // fijo para cada línea
    const auto sliver = [&](Vec2 a, Vec2 b, double w) {  // cuña con la punta en b
        const double l = std::max(len(a, b), 1e-9), nx = -(b.y - a.y) / l * w / 2, ny = (b.x - a.x) / l * w / 2;
        out.push_back({{{{a.x + nx, a.y + ny}, b, {a.x - nx, a.y - ny}}}, e.color, 0, true});
    };
    if (e.type == Effect::Type::Focus) {
        const Vec2 c{r.x + r.w * e.x, r.y + r.h * e.y};
        const int n = 24 + int(e.density * 150);
        const double away = r.w + r.h;
        for (int i = 0; i < n; ++i) {
            const auto [s, k] = art::det::sincos(2 * art::kPi * (i + 0.8 * dice(i, 1)) / n);
            // La zona libre es una elipse con las proporciones del panel.
            const double free = e.clear * (0.85 + 0.45 * dice(i, 2)) / 2, tip = free * r.w * r.h / std::max(1e-6, std::sqrt(r.h * r.h * k * k + r.w * r.w * s * s));
            sliver({c.x + k * away, c.y + s * away}, {c.x + k * tip, c.y + s * tip}, e.width * (0.4 + dice(i, 3)) * 5);
        }
    } else {
        const auto [s, k] = art::det::sincos(art::rad(-e.angle));
        const double span = std::sqrt(r.w * r.w + r.h * r.h);
        const Vec2 c{r.x + r.w / 2, r.y + r.h / 2};
        const int n = 10 + int(e.density * 90);
        for (int i = 0; i < n; ++i) {
            const double v = ((i + dice(i, 1)) / n - 0.5) * span, off = v / (r.h / 2) - (2 * e.y - 1);
            if (std::fabs(off) < e.clear * (0.7 + 0.5 * dice(i, 4))) continue;
            const double u = (dice(i, 2) - 0.7) * span, l = span * (0.25 + 0.5 * dice(i, 3));
            const Vec2 a{c.x + u * k - v * s, c.y + u * s + v * k}, b{a.x + l * k, a.y + l * s}, z{a.x - l * 0.3 * k, a.y - l * 0.3 * s};
            const double w = e.width * (0.4 + dice(i, 5));
            sliver(a, b, w);
            sliver(a, z, w);
        }
    }
    return out;
}
art::Image composePage(const Comic& c, size_t page, const Resources& res, const ComposeOptions& o) {
    const double k = o.dpi / 25.4, b = o.bleed ? c.format.bleed : 0;
    art::Image im;
    im.width = std::max(1, px((c.format.width + 2 * b) * k));
    im.height = std::max(1, px((c.format.height + 2 * b) * k));
    const StyleMap& styles = res.styles;
    im.rgb.assign(size_t(im.width) * size_t(im.height) * 3, 255);
    const auto pictures = [&](bool behind) {
        for (const Picture& p : c.pages[page].pictures) if (p.behind == behind) paint(im, p, *c.assets.at(p.asset), k, b * k, b * k);
    };
    pictures(true);
    for (const Panel& p : c.pages.at(page).panels) {
        if (o.cancelled && o.cancelled()) return {};
        const Rect r = p.box();
        const int x0 = px((r.x + b) * k), y0 = px((r.y + b) * k), w = std::max(1, px((r.x + r.w + b) * k) - x0), h = std::max(1, px((r.y + r.h + b) * k) - y0);
        art::RenderSettings rs;
        rs.width = w; rs.height = h; rs.dpi = o.dpi; rs.samples = o.samples; rs.threads = o.threads; rs.draft = o.draft; rs.cancelled = o.cancelled;
        art::Image art;
        if (p.blank()) art.rgb.assign(size_t(w) * size_t(h) * 3, 255);
        else {
            const View v = stageView(c, p, styles);
            uint64_t key = 0;
            if (o.cache) {
                key = o.cache->sceneKey(c.project.scenes.at(p.scene));
                for (const char ch : art::cameraToJson(p.camera).dump()) key = mixKey(key, ch);
                for (const char ch : v.style.name) key = mixKey(key, ch);
                for (const double x : {double(w), double(h), o.dpi, double(o.samples), double(p.draft.stage == Stage::Blocks), double(o.draft)}) key = mixKey(key, x);
            }
            const art::Image* kept = o.cache ? o.cache->find(key) : nullptr;
            art = kept ? *kept : art::render(v.s ? *v.s : v.scene, p.camera, v.style, rs);
            if (art.rgb.empty()) return {};                       // cancelada
            if (o.cache && !kept) o.cache->put(key, art);
        }
        if (art.width < 1) { art.width = w; art.height = h; }
        const bool gray = monochrome(c, p, styles);
        for (const Shape& s : guideShapes(c, p)) paint(art, s, k, b * k - x0, b * k - y0);
        for (Shape& s : effectShapes(p)) { if (gray) s.color = toGray(s.color); paint(art, s, k, b * k - x0, b * k - y0); }
        const std::vector<Mark> hand = marks(p, gray && p.draft.stage < Stage::Sketch);
        Rubbed rubbed;
        for (const Mark& m : hand) paint(art, markCover(m, k, b * k - x0, b * k - y0, w, h, rubbed), m.shape.color, m.opacity);

        const art::Color edgeColor = gray ? toGray(p.border.color) : p.border.color;
        // Distancia con signo al contorno: da antialias, borde y difuminado a la vez.
        std::vector<Vec2> line = outline(p);
        for (Vec2& v : line) v = {(v.x + b) * k - x0, (v.y + b) * k - y0};
        const double half = p.border.visible ? p.border.width * k / 2 : 0, fade = p.border.feather * k;
        const double reach = std::max(half * 1.4, fade) + 2;
        const int pad = int(half * 1.4 + 0.6 * k) + 2, W = w + 2 * pad, H = h + 2 * pad;
        std::vector<float> dist(size_t(W) * size_t(H), float(reach * reach));
        std::vector<double> cross;
        for (size_t i = 0; i < line.size(); ++i) {
            const Vec2 a = line[i], e = line[(i + 1) % line.size()], d{e.x - a.x, e.y - a.y};
            const double l2 = d.x * d.x + d.y * d.y;
            const int xa = std::max(0, int(std::floor(std::min(a.x, e.x) - reach)) + pad), xb = std::min(W - 1, int(std::ceil(std::max(a.x, e.x) + reach)) + pad);
            const int ya = std::max(0, int(std::floor(std::min(a.y, e.y) - reach)) + pad), yb = std::min(H - 1, int(std::ceil(std::max(a.y, e.y) + reach)) + pad);
            for (int y = ya; y <= yb; ++y)
                for (int x = xa; x <= xb; ++x) {
                    const double qx = x - pad + 0.5 - a.x, qy = y - pad + 0.5 - a.y;
                    const double t = l2 > 0 ? std::clamp((qx * d.x + qy * d.y) / l2, 0.0, 1.0) : 0;
                    const double ex = qx - d.x * t, ey = qy - d.y * t;
                    float& s = dist[size_t(y) * size_t(W) + size_t(x)];
                    s = std::min(s, float(ex * ex + ey * ey));
                }
        }
        for (int y = 0; y < H; ++y) {
            const int Y = y - pad + y0;
            if (Y < 0 || Y >= im.height) continue;
            const double cy = y - pad + 0.5;
            cross.clear();
            for (size_t i = 0; i < line.size(); ++i) {
                const Vec2 a = line[i], e = line[(i + 1) % line.size()];
                if ((a.y > cy) != (e.y > cy)) cross.push_back(a.x + (e.x - a.x) * (cy - a.y) / (e.y - a.y));
            }
            std::sort(cross.begin(), cross.end());
            size_t next = 0;
            for (int x = 0; x < W; ++x) {
                const double cx = x - pad + 0.5;
                while (next < cross.size() && cross[next] <= cx) ++next;
                const int X = x - pad + x0;
                if (X < 0 || X >= im.width) continue;
                const double d = std::sqrt(double(dist[size_t(y) * size_t(W) + size_t(x)])) * (next & 1 ? 1 : -1);
                double cover = fade > 0 ? std::clamp(d / fade, 0.0, 1.0) : std::clamp(d + 0.5, 0.0, 1.0);
                if (fade > 0) cover = cover * cover * (3 - 2 * cover);
                double hw = half;
                if (p.border.line == LineType::Natural) hw *= penWobble(X / k - b, Y / k - b);
                const double edge = half > 0 ? std::clamp(hw - std::fabs(d) + 0.5, 0.0, 1.0) : 0;
                if (cover <= 0 && edge <= 0) continue;
                uint8_t* out = &im.rgb[(size_t(Y) * size_t(im.width) + size_t(X)) * 3];
                // El trazo natural puede salir de la caja: se repite el píxel del borde.
                const uint8_t* src = &art.rgb[(size_t(std::clamp(y - pad, 0, h - 1)) * size_t(w) + size_t(std::clamp(x - pad, 0, w - 1))) * 3];
                const uint8_t ink[3] = {edgeColor.r, edgeColor.g, edgeColor.b};
                for (int q = 0; q < 3; ++q) {
                    const double v = out[q] + (src[q] - out[q]) * cover;
                    out[q] = uint8_t(v + (ink[q] - v) * edge + 0.5);
                }
            }
        }
    }
    pictures(false);
    for (const Text& t : c.pages[page].texts)
        for (const Shape& s : pageText(c, c.pages[page], t, res)) paint(im, s, k, b * k, b * k);
    return im;
}
art::PdfCanvas vectorPage(const Comic& c, size_t page, const Resources& res, double bleed, double rasterDpi, int* rasterPanels) {
    constexpr double kDpi = 1200, kMaxPixels = 60e6;  // resolución a la que se buscan los contornos
    constexpr double kTrap = 0.09;
    art::PdfCanvas out;
    out.save();
    out.clip({{{-bleed, -bleed}, {c.format.width + bleed, -bleed}, {c.format.width + bleed, c.format.height + bleed}, {-bleed, c.format.height + bleed}}});
    for (const Picture& p : c.pages.at(page).pictures) if (p.behind) draw(out, p, *c.assets.at(p.asset));
    for (const Panel& p : c.pages[page].panels) {
        const std::vector<Vec2> line = outline(p);
        const Rect r = p.box();
        View view{{}, nullptr, {}};
        if (!p.blank()) view = stageView(c, p, res.styles);
        const art::Style& style = view.style;
        const art::Scene& seen = view.s ? *view.s : view.scene;
        const bool blank = p.blank(), fade = p.border.feather > 0;
        out.save();
        out.clip({line});
        art::RenderSettings rs;
        const auto shoot = [&](double dpi, int samples) {
            rs.dpi = dpi; rs.samples = samples;
            rs.width = std::clamp(px(r.w * dpi / 25.4), 1, 20000);
            rs.height = std::clamp(px(r.h * dpi / 25.4), 1, 20000);
            return art::render(seen, p.camera, style, rs);
        };
        if (fade) {  // solo la máscara es una imagen, a 100 ppp porque varía despacio
            const int mw = std::max(2, px(r.w * 100 / 25.4)), mh = std::max(2, px(r.h * 100 / 25.4));
            std::vector<uint8_t> alpha(size_t(mw) * size_t(mh));
            for (int y = 0; y < mh; ++y)
                for (int x = 0; x < mw; ++x) {
                    const Vec2 q{r.x + (x + 0.5) * r.w / mw, r.y + (y + 0.5) * r.h / mh};
                    double d = p.border.feather;
                    for (size_t i = 0; i < line.size() && d > 0; ++i) {
                        const Vec2 a = line[i], e = line[(i + 1) % line.size()];
                        const double ex = e.x - a.x, ey = e.y - a.y, l2 = ex * ex + ey * ey;
                        const double t = l2 > 0 ? std::clamp(((q.x - a.x) * ex + (q.y - a.y) * ey) / l2, 0.0, 1.0) : 0;
                        d = std::min(d, len(q, {a.x + ex * t, a.y + ey * t}));
                    }
                    const double v = d / p.border.feather;
                    alpha[size_t(y) * size_t(mw) + size_t(x)] = uint8_t(v * v * (3 - 2 * v) * 255 + 0.5);
                }
            out.mask(mw, mh, std::move(alpha), r.x, r.y, r.w, r.h);
        }
        if (blank) out.fill({line}, {255, 255, 255});
        std::vector<art::Region> zones;
        bool flat = false;
        if (!blank && !(style.tone == art::Tone::Cel && style.bands == 0)) {
            std::vector<uint8_t> sky;
            rs.sky = &sky;
            rs.shadowTile = 4;
            rs.detail = 3;
            const art::Image im = shoot(std::min(kDpi, std::sqrt(kMaxPixels / (r.w * r.h)) * 25.4), 1);
            rs.sky = nullptr;
            rs.shadowTile = rs.detail = 1;
            flat = art::vectorize(im, &sky, 1.2, 4000, zones);
            if (flat && std::find(sky.begin(), sky.end(), uint8_t(1)) != sky.end()) {
                const art::Scene& s = c.project.scenes[p.scene];
                const auto tint = [&](art::Color k) {
                    if (style.color) return k;
                    const auto g = uint8_t(k.r * 0.299 + k.g * 0.587 + k.b * 0.114 + 0.5);
                    return art::Color{g, g, g};
                };
                const auto [top, low] = art::weatherSky(s);
                out.gradient(r.x, r.y, r.w, r.h, tint(top), tint(low));
            }
        }
        if (flat) {
            const double kx = r.w / rs.width, ky = r.h / rs.height, k = (kx + ky) / 2;
            const auto ink = [&](const art::Region& z) { return z.color.r == style.ink.r && z.color.g == style.ink.g && z.color.b == style.ink.b; };
            const art::Scene& s = c.project.scenes[p.scene];
            const bool wet = s.weather.rain > 0 || s.weather.snow > 0;
            const art::Color tone = wet ? art::dropTone(s, style) : art::Color{};
            const auto drop = [&](const art::Region& z) { return wet && z.color.r == tone.r && z.color.g == tone.g && z.color.b == tone.b; };
            // La tinta y las gotas, al final y sin ensanchar: conservan su grosor exacto.
            for (const art::Region& z : zones) if (!ink(z) && !drop(z)) out.fill(z.paths, z.color, k, {r.x, r.y}, kTrap);
            for (const art::Region& z : zones) if (ink(z)) out.fill(z.paths, z.color, k, {r.x, r.y}, 0);
            for (const art::Region& z : zones) if (drop(z) && !ink(z)) out.fill(z.paths, z.color, k, {r.x, r.y}, 0);
        } else if (!blank) {
            out.image(shoot(rasterDpi, 3), r.x, r.y, r.w, r.h);
            if (rasterPanels) ++*rasterPanels;
        }
        for (const Shape& s : guideShapes(c, p)) out.stroke(s.lines, s.color, s.stroke, false);
        const bool gray = monochrome(c, p, res.styles);
        for (const Shape& s : effectShapes(p)) out.fill(s.lines, gray ? toGray(s.color) : s.color);
        for (const Mark& m : marks(p, gray && p.draft.stage < Stage::Sketch)) {
            out.save();
            if (m.opacity < 1) out.opacity(m.opacity);
            if (m.erased.empty()) out.fill(m.shape.lines, m.shape.color);
            else {  // lo borrado se recorta calculando otra vez el contorno
                const Limits z = limits(m.shape);
                const double x0 = std::max(z.x0, r.x) - 0.1, y0 = std::max(z.y0, r.y) - 0.1, zw = std::min(z.x1, r.x + r.w) + 0.1 - x0, zh = std::min(z.y1, r.y + r.h) + 0.1 - y0;
                if (zw > 0 && zh > 0) {
                    const double k = std::min(kDpi, std::sqrt(kMaxPixels / 2 / (zw * zh)) * 25.4) / 25.4;
                    art::Image mask;
                    mask.width = px(zw * k) + 1; mask.height = px(zh * k) + 1;
                    const size_t n = size_t(mask.width) * size_t(mask.height);
                    mask.rgb.assign(n * 3, 255);
                    std::vector<uint8_t> skip(n, 1);
                    Rubbed rubbed;
                    const Coverage a = markCover(m, k, -x0 * k, -y0 * k, mask.width, mask.height, rubbed);
                    for (int y = 0; y < a.h; ++y)
                        for (int x = 0; x < a.w; ++x)
                            if (a.a[size_t(y) * size_t(a.w) + size_t(x)] > 0.5f) {
                                const size_t i = size_t(y + a.y) * size_t(mask.width) + size_t(x + a.x);
                                skip[i] = 0;
                                mask.rgb[i * 3] = mask.rgb[i * 3 + 1] = mask.rgb[i * 3 + 2] = 0;
                            }
                    std::vector<art::Region> parts;
                    if (std::find(skip.begin(), skip.end(), uint8_t(0)) != skip.end() && art::vectorize(mask, &skip, 0.6, 4, parts))
                        for (const art::Region& q : parts) if (q.color.r == 0) out.fill(q.paths, m.shape.color, 1 / k, {x0, y0}, 0);
                }
            }
            out.restore();
        }
        out.restore();
        if (!p.border.visible || p.border.width <= 0) continue;
        if (p.border.line != LineType::Natural) { out.stroke({line}, gray ? toGray(p.border.color) : p.border.color, p.border.width, true); continue; }
        // Trazo natural: anillo cuyo grosor varía a lo largo de la línea.
        art::Polyline outer, inner;
        for (size_t i = 0; i < line.size(); ++i) {
            const Vec2 a = line[(i + line.size() - 1) % line.size()], v = line[i], b = line[(i + 1) % line.size()];
            const double l = std::max(len(a, b), 1e-9), nx = (b.y - a.y) / l, ny = -(b.x - a.x) / l, hw = p.border.width / 2 * penWobble(v.x, v.y);
            outer.push_back({v.x + nx * hw, v.y + ny * hw});
            inner.push_back({v.x - nx * hw, v.y - ny * hw});
        }
        out.fill({outer, inner}, gray ? toGray(p.border.color) : p.border.color, true);
    }
    for (const Picture& p : c.pages[page].pictures) if (!p.behind) draw(out, p, *c.assets.at(p.asset));
    for (const Text& t : c.pages[page].texts)
        for (const Shape& s : pageText(c, c.pages[page], t, res)) {
            if (s.stroke > 0) out.stroke(s.lines, s.color, s.stroke, s.closed);
            else out.fill(s.lines, s.color);
        }
    out.restore();
    return out;
}
bool exportVectorPdf(const Comic& c, const Resources& res, const art::fs::path& file, bool bleed, const Progress& progress, int* rasterPanels) {
    art::PdfWriter pdf(c.project.title, c.project.author);
    const double b = bleed ? c.format.bleed : 0;
    for (size_t i = 0; i < c.pages.size(); ++i) {
        if (progress && !progress(i, c.pages.size())) return false;
        pdf.addPage(vectorPage(c, i, res, b, 300, rasterPanels), c.format.width, c.format.height, b);
    }
    art::writeFile(file, pdf.finish());
    return true;
}
bool exportPdf(const Comic& c, const Resources& res, const art::fs::path& file, double dpi, bool bleed, const Progress& progress) {
    art::PdfWriter pdf(c.project.title, c.project.author);
    ComposeOptions o;
    o.dpi = dpi; o.bleed = bleed;
    for (size_t i = 0; i < c.pages.size(); ++i) {
        if (progress && !progress(i, c.pages.size())) return false;
        pdf.addPage(composePage(c, i, res, o), c.format.width, c.format.height, bleed ? c.format.bleed : 0);
    }
    art::writeFile(file, pdf.finish());
    return true;
}
bool exportCbz(const Comic& c, const Resources& res, const art::fs::path& file, double dpi, const Progress& progress) {
    std::vector<art::ZipEntry> z;
    ComposeOptions o;
    o.dpi = dpi; o.bleed = false;
    for (size_t i = 0; i < c.pages.size(); ++i) {
        if (progress && !progress(i, c.pages.size())) return false;
        std::string n = std::to_string(i);
        n.insert(0, n.size() < 4 ? 4 - n.size() : 0, '0');
        z.push_back({n + ".png", art::pngEncode(composePage(c, i, res, o), dpi)});
    }
    const auto xml = [](const std::string& t) {
        std::string r;
        for (const char ch : t) r += ch == '&' ? "&amp;" : ch == '<' ? "&lt;" : ch == '>' ? "&gt;" : std::string(1, ch);
        return r;
    };
    z.push_back({"ComicInfo.xml", "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<ComicInfo>\n  <Title>" + xml(c.project.title) + "</Title>\n  <Writer>" +
                 xml(c.project.author) + "</Writer>\n  <PageCount>" + std::to_string(c.pages.size()) + "</PageCount>\n</ComicInfo>\n"});
    art::writeFile(file, art::zipWrite(z));
    return true;
}
}  // namespace comic
