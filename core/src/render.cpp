// La imagen se divide en franjas independientes. Cada una tiene sus propios
// búferes y un margen igual al grosor máximo de línea, así que el resultado no
// depende del reparto entre hilos y la memoria no crece con el alto de página.
#include "artcore/i18n.hpp"
#include "artcore/render.hpp"
#include "artcore/building.hpp"
#include "artcore/construction.hpp"
#include "surface.hpp"
#include "parallel.hpp"
#include "brush.hpp"
#include "field.hpp"
#include <algorithm>
#include <atomic>
#include <cstring>
#include <deque>
#include <exception>
#include <limits>
#include <map>
#include <mutex>
#include <numeric>
#include <stdexcept>
#include <tuple>
#include <unordered_set>
namespace art {
Style Style::fromJson(const Json& j) {
    Style s;
    const auto col = [&](const char* k, Color d) {
        if (j[k].isNull()) return d;
        const auto& a = j[k].items();
        if (a.size() != 3) throw std::runtime_error(tr("estilo: color no válido"));
        uint8_t v[3];
        for (size_t i = 0; i < 3; ++i) v[i] = uint8_t(std::clamp(a[i].number(), 0.0, 255.0));
        return Color{v[0], v[1], v[2]};
    };
    const std::string t = j.string("tone", "cel");
    if (t == "cel") s.tone = Tone::Cel;
    else if (t == "dots") s.tone = Tone::Dots;
    else if (t == "ink") s.tone = Tone::Ink;
    else if (t == "none") s.tone = Tone::None;
    else throw std::runtime_error(tr("estilo: tono desconocido: ") + t);
    const std::string d = j.string("drawing", "");
    if (d == "tinta") s.drawing = Drawing::Brush;
    else if (d == "boligrafo") s.drawing = Drawing::Pen;
    else if (!d.empty()) throw std::runtime_error(tr("estilo: dibujo desconocido: ") + d);
    if (s.drawing != Drawing::None) s.tone = Tone::Cel;
    s.name = j.string("name", "");
    s.color = j.boolean("color", s.color);
    s.bands = int(std::clamp(j.number("bands", s.bands), 0.0, 32.0));
    s.ambient = std::clamp(j.number("ambient", s.ambient), 0.0, 1.0);
    s.inkThreshold = std::clamp(j.number("inkThreshold", s.inkThreshold), 0.0, 1.0);
    s.dotMm = std::clamp(j.number("dotMm", s.dotMm), 0.1, 20.0);
    s.lineMm = std::clamp(j.number("lineMm", s.lineMm), 0.0, 5.0);
    s.lineWobble = std::clamp(j.number("lineWobble", s.lineWobble), 0.0, 1.0);
    s.creaseDeg = std::clamp(j.number("creaseDeg", s.creaseDeg), 1.0, 180.0);
    s.background = j.boolean("background", s.background);
    s.softSun = std::clamp(j.number("softSun", s.softSun), 0.0, 30.0);
    s.occlusion = std::clamp(j.number("occlusion", s.occlusion), 0.0, 1.0);
    s.gloss = std::clamp(j.number("gloss", s.gloss), 0.0, 3.0);
    s.haze = std::clamp(j.number("haze", s.haze), 0.0, 1e5);
    s.texture = j.boolean("texture", s.texture);
    s.clouds = j.boolean("clouds", s.clouds);
    s.shadowTint = col("shadowTint", s.shadowTint);
    s.ink = col("ink", s.ink);
    s.paper = col("paper", s.paper);
    return s;
}
namespace {
constexpr uint32_t kNone = UINT32_MAX;
constexpr float kFar = -std::numeric_limits<float>::infinity();

// Triángulo proyectado. e_i(x,y) = a x + b y + c son coordenadas baricéntricas
// de pantalla. La profundidad es lineal en pantalla y crece hacia la cámara.
struct ScreenTri {
    double a[3], b[3], c[3];
    double da, db, dc;
    double q[3];                 // 1/distancia por vértice (1 en ortográfica)
    double x0, x1, y0, y1;
    Vec3 n[3];
    float rest[3][3];            // posición en el sistema propio, para dibujos y texturas
    uint32_t node;               // pieza
};

// Jerarquía de cajas para rayos de sombra.
struct Bvh {
    struct Tri { Vec3 v, e1, e2; uint32_t node, group, piece = 0; };
    struct Box { Vec3 lo{1e30, 1e30, 1e30}, hi{-1e30, -1e30, -1e30}; };
    struct Cell { Box box; uint32_t first, count, right; };
    std::vector<Tri> tris;
    std::vector<Cell> cells;

    static void grow(Box& b, const Vec3& p) {
        b.lo = {std::min(b.lo.x, p.x), std::min(b.lo.y, p.y), std::min(b.lo.z, p.z)};
        b.hi = {std::max(b.hi.x, p.x), std::max(b.hi.y, p.y), std::max(b.hi.z, p.z)};
    }
    static Vec3 mid(const Tri& t) { return t.v + (t.e1 + t.e2) * (1.0 / 3.0); }
    static double axis(const Vec3& v, int k) { return k == 0 ? v.x : k == 1 ? v.y : v.z; }
    void build() {
        if (tris.empty()) return;
        // Se ordenan los índices, no los triángulos, que pesan mucho más.
        std::vector<Item> items(tris.size());
        for (uint32_t i = 0; i < items.size(); ++i) {
            const Tri& t = tris[i];
            Item& it = items[i];
            grow(it.box, t.v); grow(it.box, t.v + t.e1); grow(it.box, t.v + t.e2);
            it.mid = mid(t); it.at = i;
        }
        cells.reserve(tris.size());
        split(items, 0, uint32_t(items.size()), 0);
        std::vector<Tri> sorted;
        sorted.reserve(tris.size());
        for (const Item& it : items) sorted.push_back(tris[it.at]);
        tris = std::move(sorted);
        cells.shrink_to_fit();
    }
    struct Item { Box box; Vec3 mid; uint32_t at; };
    void split(std::vector<Item>& items, uint32_t first, uint32_t count, int depth) {
        const uint32_t me = uint32_t(cells.size());
        Cell c{{}, first, count, 0};
        Box mids;
        for (uint32_t i = first; i < first + count; ++i) {
            const Item& t = items[i];
            grow(c.box, t.box.lo); grow(c.box, t.box.hi);
            grow(mids, t.mid);
        }
        // Holgura para que el redondeo nunca descarte una caja tocada.
        const Vec3 pad{1e-7, 1e-7, 1e-7};
        c.box.lo = c.box.lo - pad; c.box.hi = c.box.hi + pad;
        cells.push_back(c);
        if (count <= 4 || depth >= 48) return;
        const Vec3 d = mids.hi - mids.lo;
        const int k = d.x >= d.y && d.x >= d.z ? 0 : d.y >= d.z ? 1 : 2;
        const double cut = (axis(mids.lo, k) + axis(mids.hi, k)) * 0.5;
        const auto b = items.begin() + first;
        uint32_t left = uint32_t(std::partition(b, b + count, [&](const Item& t) { return axis(t.mid, k) < cut; }) - b);
        if (left == 0 || left == count) left = count / 2;
        cells[me].count = 0;
        split(items, first, left, depth + 1);
        cells[me].right = uint32_t(cells.size());
        split(items, first + left, count - left, depth + 1);
    }
    static bool touches(const Box& box, const Vec3& o, const Vec3& d, const Vec3& inv, double most) {
        double t0 = 0, t1 = most;
        const auto slab = [&](double lo, double hi, double oo, double dd, double iv) {
            if (dd == 0) { if (oo < lo || oo > hi) t1 = -1; return; }
            const double a = (lo - oo) * iv, b = (hi - oo) * iv;
            t0 = std::max(t0, std::min(a, b)); t1 = std::min(t1, std::max(a, b));
        };
        slab(box.lo.x, box.hi.x, o.x, d.x, inv.x);
        slab(box.lo.y, box.hi.y, o.y, d.y, inv.y);
        slab(box.lo.z, box.hi.z, o.z, d.z, inv.z);
        return t0 <= t1;
    }
    // Las primitivas son convexas: no pueden darse sombra a sí mismas, y
    // excluirlas evita el "acné" sin ajustar márgenes. En una piel se excluye el
    // mismo hueso y se pide una distancia mínima (own) al resto del personaje.
    bool blocked(const Vec3& o, const Vec3& d, uint32_t self, uint32_t group = kNone, double own = 1e-5, double most = 1e30, const Tri** nearest = nullptr, double* where = nullptr) const {
        if (cells.empty()) return false;
        bool found = false;
        const Vec3 inv{1 / d.x, 1 / d.y, 1 / d.z};
        uint32_t stack[64];
        int n = 0;
        stack[n++] = 0;
        while (n) {
            const uint32_t i = stack[--n];
            const Cell& c = cells[i];
            if (!touches(c.box, o, d, inv, most)) continue;
            if (!c.count) { stack[n++] = c.right; stack[n++] = i + 1; continue; }
            for (uint32_t k = c.first; k < c.first + c.count; ++k) {
                const Tri& t = tris[k];
                if (t.node == self) continue;
                const Vec3 p = cross(d, t.e2);
                const double det = dot(t.e1, p);
                if (std::fabs(det) < 1e-14) continue;
                const Vec3 s = o - t.v;
                const double u = dot(s, p) / det;
                if (u < 0 || u > 1) continue;
                const Vec3 q = cross(s, t.e1);
                const double v = dot(d, q) / det;
                if (v < 0 || u + v > 1) continue;
                const double at = dot(t.e2, q) / det;
                if (at > (t.group == group ? own : 1e-5) && at < most) {
                    if (!nearest) return true;
                    most = at; *nearest = &t; *where = at; found = true;     // el más cercano, para los reflejos
                }
            }
        }
        return found;
    }
};
// Sombras de toda la escena: un árbol por elemento y otro, pequeño, que los reúne. Los de los elementos que
// no han cambiado se guardan de un dibujo al siguiente: al mover la cámara o una silla no se rehace el resto.
struct Shade {
    using Part = std::shared_ptr<const Bvh>;
    std::vector<std::vector<Bvh::Tri>> raw;              // por elemento, antes de construir
    std::vector<Part> parts;
    Bvh top;                                             // cajas de los árboles; sus hojas son índices de "parts"
    std::vector<uint32_t> order;

    std::vector<Bvh::Tri>& of(uint32_t unit) { if (raw.size() <= unit) raw.resize(unit + 1); return raw[unit]; }
    static uint64_t key(const std::vector<Bvh::Tri>& t) {
        uint64_t h = 1469598103934665603ull ^ t.size();
        const auto mix = [&](uint64_t v) { h = (h ^ v) * 0x9E3779B97F4A7C15ull; h ^= h >> 32; };
        const auto put = [&](const Vec3& v) { for (const double x : {v.x, v.y, v.z}) { uint64_t b; std::memcpy(&b, &x, 8); mix(b); } };
        for (const Bvh::Tri& q : t) { put(q.v); put(q.e1); put(q.e2); mix((uint64_t(q.node) << 32) | q.group); mix(q.piece); }
        return h;
    }
    void build(int threads) {
        struct Known { uint64_t key; size_t size; Part part; };
        static std::mutex lock;
        static std::deque<Known> memory;                 // el más reciente, al final
        raw.erase(std::remove_if(raw.begin(), raw.end(), [](const auto& r) { return r.empty(); }), raw.end());
        parts.assign(raw.size(), nullptr);
        parallel(raw.size(), [&](size_t i) {
            const uint64_t k = key(raw[i]);
            const size_t n = raw[i].size();
            {
                const std::lock_guard<std::mutex> g(lock);
                for (auto m = memory.rbegin(); m != memory.rend(); ++m) if (m->key == k && m->size == n) { parts[i] = m->part; return; }
            }
            auto made = std::make_shared<Bvh>();
            made->tris = std::move(raw[i]);
            made->build();
            parts[i] = made;
            const std::lock_guard<std::mutex> g(lock);
            memory.push_back({k, n, made});
        }, threads);
        raw.clear(); raw.shrink_to_fit();
        {
            // Se conserva lo usado ahora y, de lo anterior, hasta unos 150 MB.
            const std::lock_guard<std::mutex> g(lock);
            std::unordered_set<const Bvh*> now;
            for (const Part& p : parts) now.insert(p.get());
            std::stable_partition(memory.begin(), memory.end(), [&](const Known& m) { return !now.count(m.part.get()); });
            size_t total = 0;
            for (const Known& m : memory) total += m.size;
            while (!memory.empty() && total > 1200000) { total -= memory.front().size; memory.pop_front(); }
        }
        std::vector<Bvh::Item> items(parts.size());
        for (uint32_t i = 0; i < items.size(); ++i) { items[i].box = parts[i]->cells[0].box; items[i].mid = (items[i].box.lo + items[i].box.hi) * 0.5; items[i].at = i; }
        if (!items.empty()) top.split(items, 0, uint32_t(items.size()), 0);
        for (const Bvh::Item& it : items) order.push_back(it.at);
    }
    bool blocked(const Vec3& o, const Vec3& d, uint32_t self, uint32_t group = kNone, double own = 1e-5, double most = 1e30, const Bvh::Tri** nearest = nullptr, double* where = nullptr) const {
        if (top.cells.empty()) return false;
        const Vec3 inv{1 / d.x, 1 / d.y, 1 / d.z};
        bool found = false;
        uint32_t stack[64];
        int n = 0;
        stack[n++] = 0;
        while (n) {
            const uint32_t i = stack[--n];
            const Bvh::Cell& c = top.cells[i];
            if (!Bvh::touches(c.box, o, d, inv, most)) continue;
            if (!c.count) { stack[n++] = c.right; stack[n++] = i + 1; continue; }
            for (uint32_t k = c.first; k < c.first + c.count; ++k) {
                if (!parts[order[k]]->blocked(o, d, self, group, own, most, nearest, where)) continue;
                if (!nearest) return true;
                most = *where; found = true;
            }
        }
        return found;
    }
};

uint32_t hash2(int x, int y) {
    uint32_t h = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}
double overcast(const Weather& w) { return std::max({w.cloud, std::min(1.0, w.rain * 1.4), std::min(1.0, w.snow * 1.1), 0.7 * w.fog}); }
class Renderer {
public:
    // El dibujo en 2D ya suaviza sus trazos: con dos muestras basta, y con una en imágenes muy grandes.
    static int samplesFor(const Style& st, const RenderSettings& rs) {
        return st.drawing == Drawing::None ? rs.samples : rs.samples > 1 && double(rs.width) * rs.height * 4 <= 14e6 ? 2 : 1;
    }
    Renderer(const Scene& s, const Camera& c, const Style& st, const RenderSettings& rs)
        : scene_(s), cam_(c), st_(st), rs_(rs), ss_(samplesFor(st, rs)), W_(rs.width * ss_), H_(rs.height * ss_) {
        scale_ = cam_.ortho ? H_ / cam_.orthoHeight : (H_ * 0.5) / (det::sin(cam_.fovY / 2) / det::cos(cam_.fovY / 2));
        camWorld_ = cam_.pose.matrix();
        camView_ = camWorld_.rigidInverse();
        pxPerMm_ = rs.dpi / 25.4 * ss_;
        radius_ = st.lineMm * 0.5 * pxPerMm_;
        margin_ = st.lineMm > 0 && st.drawing == Drawing::None ? int(std::ceil(radius_ * (1 + st.lineWobble))) + 2 : 0;
        creaseCos_ = det::cos(rad(st.creaseDeg));
        skinCos_ = det::cos(rad(std::max(st.creaseDeg, 85.0)));
        soft_ = st.tone == Tone::Cel && (st.softSun > 0 || st.occlusion > 0);
        if (soft_) {
            grid_ = std::max(2, int(0.28 * pxPerMm_ + 0.5));
            margin_ = std::max(margin_, grid_ + 2);
        }
        dotStep_ = 2 * kPi / (st.dotMm * pxPerMm_);
        ambient_ = st.ambient;
        // Dentro de un cuarto cerrado la luz rebota en las paredes.
        for (const Node& n : scene_.nodes()) if (n.building && n.building->kind == "habitacion" && n.building->get("luz") > 0.5) { ambient_ = std::min(1.0, ambient_ * 1.6); break; }
        std::tie(top_, low_) = weatherSky(s);
        sun_ = 1; softSun_ = st.softSun;
        const Weather& w = s.weather;
        if ((air_ = w.any())) {
            const double gray = overcast(w);
            sun_ = (1 - 0.55 * gray) * (1 - 0.55 * w.night) * (1 - 0.35 * w.fog);
            ambient_ = std::min(1.0, ambient_ * (1 + (soft_ ? 0.95 : 0.9) * gray) + (soft_ ? 0 : 0.10 * gray)) * (1 - 0.25 * w.night);
            softSun_ += st.softSun > 0 ? 16 * gray : 0;
            const double f = std::max({w.fog, 0.30 * w.rain, 0.40 * w.snow});
            fog_ = f > 0.01 ? 7 + 420 * (1 - f) * (1 - f) * (1 - f) : 0;
            wet_ = w.rain * (1 - w.snow);
            // La lluvia cae hacia abajo y con el viento; en la imagen, según mire la cámara.
            const Vec3 side = camWorld_.rotate({1, 0, 0}), v = camWorld_.rigidInverse().rotate(normalized(Vec3{0, 0, -1} + side * (w.wind * 0.75)));
            const double l = std::sqrt(v.x * v.x + v.y * v.y);
            fall_ = l > 1e-6 ? Vec3{v.x / l, -v.y / l, std::max(0.3, l)} : Vec3{0, 1, 0.3};
        }
        for (const Light& l : s.lights) lights_.push_back({normalized(l.toLight), l.intensity * sun_, l.shadows});
        prepare();
    }
    Image run() {
        if (st_.drawing != Drawing::None) return runDrawn();
        Image im;
        im.width = rs_.width; im.height = rs_.height;
        im.rgb.resize(size_t(im.width) * size_t(im.height) * 3);
        if (rs_.sky) rs_.sky->assign(size_t(im.width) * size_t(im.height), 0);
        const size_t bands = size_t((rs_.height + kBand - 1) / kBand);
        parallel(bands, [&](size_t i) {
            thread_local Band b;
            stopIf();
            drawBand(b, int(i) * kBand, std::min(rs_.height, int(i + 1) * kBand), im);
        }, rs_.threads);
        return im;
    }

    struct Stopped {};

private:
    void stopIf() const { if (rs_.cancelled && rs_.cancelled()) throw Stopped{}; }
    static constexpr int kBand = 32;
    // Lo que comparten los triángulos de una primitiva, o de una capa y un hueso.
    struct Piece {
        uint32_t surface = 0, outline = 0, shadow = 0, group = kNone;
        Look look;
        bool flat = false, skin = false, hard = false, unlit = false, inked = true, smooth = false, indoor = false;
        double back = 0;                    // 1: escenario (casas, suelos); 0: personajes; lo demás, en medio
        double off = 1e-4, own = 0.02;      // separación al lanzar rayos y distancia mínima a sí misma
        Mat4 toLocal;
    };
    struct Glow { float open[4]; float air; float lamp[3] = {0, 0, 0}; };       // luz de cada fuente y cielo visible
    struct Bulb { Vec3 pos, dir; double power, reach, cosIn, cosOut; double rgb[3]; uint32_t node; double x = 0, y = 0, z = -1, size = 0; };
    struct Sun { Vec3 dir; double intensity; bool shadows; };
    struct Band {
        std::vector<float> depth;
        std::vector<uint32_t> tri;
        std::vector<Vec3> nrm;
        std::vector<uint8_t> ink;
        std::vector<Glow> glow;      // luz suave en una rejilla (open[0] < 0: vacío)
        std::vector<int8_t> tiles;   // sombra por bloque y luz: 0, 1 o -1 (mezcla)
    };

    void prepare() {
        const auto& nodes = scene_.nodes();
        const std::vector<Mat4> world = scene_.worldMatrices();
        const Mat4 view = camWorld_.rigidInverse();
        std::unordered_map<Id, uint32_t> at;
        std::vector<char> shown(nodes.size()), away_(nodes.size());         // away_: pared que se quita de en medio
        std::vector<uint32_t> bodies;
        static std::atomic<size_t> last{0};              // la vez anterior da una buena idea del tamaño
        tris_.reserve(std::min<size_t>(last, 4000000));
        outline_.resize(nodes.size());
        unit_.resize(nodes.size());
        std::vector<char> made_(nodes.size()), worn(nodes.size());
        const auto held = [&](uint32_t i) { return worn[i] != 0; };
        for (uint32_t i = 0; i < nodes.size(); ++i) {
            const Node& n = nodes[i];
            at[n.id] = i;
            const uint32_t par = n.parent ? at.at(n.parent) : kNone;
            shown[i] = n.visible && (par == kNone || shown[par]);
            away_[i] = (par != kNone && away_[par]) || cutAway(n, world[i], cam_);
            unit_[i] = par == kNone || n.unit ? i : unit_[par];
            made_[i] = n.building || (par != kNone && made_[par] && !n.unit);
            outline_[i] = n.joinOutline && par != kNone ? outline_[par] : i;
            worn[i] = n.skinned() || (par != kNone && worn[par]);           // lo que lleva alguien va con él
            if (!shown[i]) continue;
            if (n.skinned()) bodies.push_back(i);
            if (n.shape.type == ShapeType::None) continue;
            Shape shape = n.shape;
            if (shape.segments > 12) shape.segments = std::min(256, shape.segments * std::max(1, rs_.detail));
            if (shape.type == ShapeType::Sculpt && shape.sculpt && !(shape.sculpt->land.x > 0) && !cam_.ortho) {
                // De lejos, un detalle menor que un píxel se calcula con la mitad de resolución.
                const double cell = shape.sculpt->cell * shape.dims.x, away = length(world[i].point({}) - cam_.pose.pos);
                if (away > 1 && cell * scale_ / ss_ / away < 0.7) {
                    auto rough = std::make_shared<Sculpt>(*shape.sculpt);
                    rough->cell *= 2; rough->key += "/2";
                    shape.sculpt = std::move(rough);
                }
            }
            const Mesh m = buildMesh(shape);
            Piece piece;
            piece.surface = i; piece.outline = outline_[i]; piece.shadow = i;
            piece.look.color = n.color; piece.look.pattern = patternByName(n.pattern); piece.look.size = n.patternSize; piece.look.shine = n.shine; piece.look.second = n.second; piece.inked = n.inked;
            piece.back = made_[i] ? 1 : held(i) ? 0 : 0.3;
            piece.flat = shape.type == ShapeType::Plane || shape.type == ShapeType::Arc;
            piece.unlit = shape.type == ShapeType::Arc || piece.look.pattern == Pattern::Light;
            if (scene_.lamps && n.lamp && n.lamp->on()) { piece.unlit = true; piece.look.color = lighter(n.lamp->color, 0.45); piece.look.pattern = Pattern::Light; }
            piece.toLocal = world[i].rigidInverse();
            piece.indoor = n.airy;
            if (shape.type == ShapeType::Sculpt && shape.sculpt) {      // no es convexa: puede darse sombra
                const double cell = std::max(shape.sculpt->cell, shape.sculpt->land.x / 320) * shape.dims.x;
                piece.smooth = true; piece.shadow = kNone; piece.group = 0x80000000u + i; piece.off = cell * 0.5; piece.own = cell * 1.5;
            }
            if (piece.look.pattern == Pattern::Glass) {                 // ventanas encendidas, siempre las mismas
                const Weather& w = scene_.weather;
                const double dim = std::max({w.night, 0.45 * w.rain, 0.35 * w.snow, 0.3 * w.fog});
                if (hash2(int(n.id), 91) % 1000 < dim * 620) piece.look.lit = std::min(1.0, 0.45 + 0.7 * w.night);
            }
            const uint32_t id = uint32_t(pieces_.size());
            pieces_.push_back(piece);
            std::vector<Vec3> wp(m.pos.size()), wn(m.pos.size()), vp(m.pos.size());
            for (size_t k = 0; k < m.pos.size(); ++k) {
                wp[k] = world[i].point(m.pos[k]);
                wn[k] = world[i].rotate(m.nrm[k]);
                vp[k] = view.point(wp[k]);
            }
            for (size_t k = 0; k < m.idx.size(); k += 3) {
                const uint32_t* v = &m.idx[k];
                if (!away_[i]) addTri(vp[v[0]], vp[v[1]], vp[v[2]], wn[v[0]], wn[v[1]], wn[v[2]], m.pos[v[0]], m.pos[v[1]], m.pos[v[2]], id, m.closed);
                if (n.castShadow && !piece.unlit) (n.airy ? walls_ : bvh_).of(unit_[i]).push_back({wp[v[0]], wp[v[1]] - wp[v[0]], wp[v[2]] - wp[v[0]], i, piece.smooth ? piece.group : kNone - 1, id});
            }
        }
        // Fuera de la vista y lejos de ella no se ven ni ellos ni su sombra: no se calculan.
        const double tx = W_ * 0.5 / scale_, ty = H_ * 0.5 / scale_, kx = std::sqrt(1 + tx * tx), ky = std::sqrt(1 + ty * ty);
        bodies.erase(std::remove_if(bodies.begin(), bodies.end(), [&](uint32_t i) {
            if (cam_.ortho) return false;
            const Vec3 p = view.point(world[i].point({0, 0, 1}));
            const double z = -p.z, most = 14;
            return z < -most || (std::fabs(p.x) - z * tx) / kx > most || (std::fabs(p.y) - z * ty) / ky > most;
        }), bodies.end());
        const bool crowd = bodies.size() > 8;           // entre mucha gente, los lejanos llevan menos detalle
        const auto level = [&](uint32_t i) {
            if (cam_.ortho || !crowd) return rs_.draft ? 0 : 1;
            const double away = length(world[i].point({0, 0, 1}) - cam_.pose.pos);
            return away > 8 && 0.0095 * scale_ / ss_ / away < 0.42 ? 2 : rs_.draft ? 0 : 1;
        };
        // Las pieles se calculan y se posan a la vez, una por hilo.
        std::vector<PosedSkin> posed(bodies.size());
        parallel(bodies.size(), [&](size_t k) { stopIf(); posed[k] = poseSkin(scene_, bodies[k], world, level(bodies[k])); }, rs_.threads);
        for (size_t k = 0; k < bodies.size(); ++k) addBody(bodies[k], view, shown, std::move(posed[k]));
        stopIf();
        bvh_.build(rs_.threads);
        walls_.build(rs_.threads);
        last = tris_.size();
        if (scene_.lamps) addBulbs(world, view, shown);
        bins_.resize(size_t((rs_.height + kBand - 1) / kBand));
        for (uint32_t i = 0; i < tris_.size(); ++i) {
            const double h = kBand * ss_;
            const int a = std::max(0, int(std::floor((std::max(tris_[i].y0, -1e6) - margin_ - 1) / h)));
            const int b = std::min(int(bins_.size()) - 1, int(std::floor((std::min(tris_[i].y1, 1e7) + margin_ + 1) / h)));
            for (int k = a; k <= b; ++k) bins_[size_t(k)].push_back(i);
        }
    }
    void addBulbs(const std::vector<Mat4>& world, const Mat4& view, const std::vector<char>& shown) {
        const auto& nodes = scene_.nodes();
        // De día el ojo casi no nota una lámpara encendida.
        const Weather& now = scene_.weather;
        double adapt = std::clamp(0.10 + 1.1 * std::max(now.night, 0.40 * overcast(now)), 0.0, 1.0);
        for (const Node& n : nodes) if (n.building && n.building->kind == "habitacion") adapt = std::max(adapt, n.building->get("luz") > 0.5 ? 0.6 : 0.3);
        for (uint32_t i = 0; i < nodes.size(); ++i) {
            const Node& n = nodes[i];
            if (!shown[i] || !n.lamp || !n.lamp->on()) continue;
            const Lamp& l = *n.lamp;
            const ShapeType t = n.shape.type;
            const bool tall = t == ShapeType::Box || t == ShapeType::Cylinder || t == ShapeType::Capsule;   // apoyadas en su base
            Bulb b;
            b.dir = normalized(world[i].rotate(l.dir));
            b.pos = world[i].point({0, 0, tall ? n.shape.dims.z / 2 : 0}) + (l.cone > 0 ? b.dir * 0.12 : Vec3{});
            b.power = l.power * adapt; b.reach = l.reach; b.node = i;
            b.cosOut = l.cone > 0 ? det::cos(rad(l.cone / 2)) : -2; b.cosIn = l.cone > 0 ? det::cos(rad(l.cone / 3.2)) : -2;
            set(b.rgb, l.color);
            for (double& v : b.rgb) v *= v;
            const Vec3 v = view.point(b.pos);
            if (!cam_.ortho && -v.z > cam_.nearZ) {
                b.z = -v.z; b.x = W_ * 0.5 + v.x * scale_ / b.z; b.y = H_ * 0.5 - v.y * scale_ / b.z;
                // De un faro solo se ve el resplandor si apunta hacia la cámara.
                const Vec3 to = normalized(cam_.pose.pos - b.pos);
                const double faces = l.cone > 0 ? std::clamp(dot(to, b.dir) * 2.0, 0.0, 1.0) : 1;
                if (faces > 0 && !bvh_.blocked(b.pos, to, i, kNone, 0.05, length(cam_.pose.pos - b.pos))) b.size = faces * scale_ / b.z * 0.10 * std::sqrt(b.power * b.reach);
            }
            bulbs_.push_back(b);
        }
        // Las más cercanas a la cámara, para que una ciudad entera no lo haga eterno.
        std::stable_sort(bulbs_.begin(), bulbs_.end(), [&](const Bulb& a, const Bulb& b) { return length(a.pos - cam_.pose.pos) - a.reach < length(b.pos - cam_.pose.pos) - b.reach; });
        if (bulbs_.size() > 48) bulbs_.resize(48);
    }
    // Luz de las lámparas que llega a un punto, en lineal. rays: 1 da sombra dura.
    void lampsAt(const Vec3& p, const Vec3& n, const Piece& q, int rays, double* out) const {
        for (const Bulb& b : bulbs_) {
            const Vec3 d = b.pos - p;
            const double r = length(d);
            if (r >= b.reach || r < 1e-6) continue;
            const Vec3 to = d * (1 / r);
            const double nl = dot(n, to);
            if (nl <= 0) continue;
            double k = b.power * nl;
            if (b.cosOut > -1.5) { const double c = std::clamp((-dot(to, b.dir) - b.cosOut) / std::max(b.cosIn - b.cosOut, 1e-6), 0.0, 1.0); k *= c * c * (3 - 2 * c); }
            const double x = r / b.reach, edge = 1 - x * x;
            k *= edge * edge * 1.7 / (1 + 14 * x * x);
            if (k < 0.003) continue;
            int seen = 0;
            for (int i = 0; i < rays; ++i) {
                const auto [s, c] = det::sincos(i * 2.399963 + 0.6);
                const Vec3 at = rays > 1 ? b.pos + Vec3{c * 0.07, s * 0.07, (i % 2) * 0.08 - 0.04} : b.pos;
                const Vec3 e = at - p;
                const double l = length(e);
                seen += !bvh_.blocked(p, e * (1 / l), q.shadow, q.group, q.own, l - 0.03) && !walls_.blocked(p, e * (1 / l), q.shadow, q.group, q.own, l - 0.03);
            }
            k *= double(seen) / rays;
            for (int j = 0; j < 3; ++j) out[j] += k * b.rgb[j];
        }
    }
    // Resplandor alrededor de cada lámpara, mayor si hay lluvia o niebla.
    void halos(double depth, double x, double y, double* c) const {
        const Weather& w = scene_.weather;
        const double thick = 0.35 + 0.9 * std::max({w.fog, 0.7 * w.rain, 0.5 * w.snow}), dark = 0.35 + 0.65 * std::max(w.night, 0.4 * w.rain);
        for (const Bulb& b : bulbs_) {
            if (b.size <= 0 || depth < b.z - 0.3) continue;
            const double r = b.size * (1 + thick), dx = (x - b.x) / r, dy = (y - b.y) / r, d2 = dx * dx + dy * dy;
            if (d2 >= 1) continue;
            const double e = (1 - d2) * (1 - d2), k = thick * dark * std::min(1.0, 0.75 * e * e + 0.45 * e / (1 + 60 * d2));
            for (int j = 0; j < 3; ++j) c[j] += (std::sqrt(b.rgb[j]) - c[j] * 0.5) * std::min(k, 1.0) * (c[j] < std::sqrt(b.rgb[j]) ? 1 : 0.2);
        }
        for (int j = 0; j < 3; ++j) c[j] = std::clamp(c[j], 0.0, 1.0);
    }
    // Cuánto tiene abierta la boca un animal: cerrada, la ranura es solo una línea oscura.
    double jawOf(const Node& root) const {
        const Node* n = scene_.find(scene_.findPart("mandibula", root.id));
        if (!n) return 0;
        for (const Node& b : creatureSkeleton(*root.creature))
            if (b.name == "mandibula") {
                const double c = std::fabs(b.local.rot.w * n->local.rot.w + b.local.rot.x * n->local.rot.x + b.local.rot.y * n->local.rot.y + b.local.rot.z * n->local.rot.z);
                return std::min(1.0, std::sqrt(std::max(0.0, 1 - c * c)) * 12);       // seno de medio giro
            }
        return 0;
    }
    // Piel continua: una pieza por capa (piel, prenda) y hueso.
    void addBody(uint32_t i, const Mat4& view, const std::vector<char>& shown, PosedSkin&& posed) {
        const Node& n = scene_.nodes()[i];
        bodies_.push_back(std::move(posed));
        roots_.push_back(i);
        const PosedSkin& p = bodies_.back();
        const Skin& k = *p.skin;
        std::vector<Vec3> vp(p.pos.size());
        for (size_t v = 0; v < vp.size(); ++v) vp[v] = view.point(p.pos[v]);
        const uint32_t base = uint32_t(scene_.nodes().size()) * uint32_t(bodies_.size());
        auto& cast = bvh_.of(uint32_t(scene_.nodes().size() + bodies_.size()));
        if (n.castShadow) cast.reserve(k.idx.size() / 3);
        static const Face calm;
        const std::shared_ptr<const Hide> hide = n.creature ? compileHide(*n.creature, jawOf(n)) : nullptr;
        inks_.push_back(hide ? std::vector<Ink>{} : compileMarks(*n.body, k));
        std::vector<std::shared_ptr<const std::vector<Trim>>> trims;
        if (n.body) for (const Json& w : n.body->wear) trims.push_back(compileTrims(w, k));
        for (size_t l = 0; l < k.layers.size(); ++l) {
            const Skin::Layer& layer = k.layers[l];
            std::vector<uint32_t> own(k.bones.size(), kNone);
            for (size_t t = layer.firstTri; t < layer.firstTri + layer.tris; ++t) {
                const size_t b = k.owner[t];
                const uint32_t node = p.nodeOf[b];
                if (!shown[node]) continue;
                if (own[b] == kNone) {
                    Piece q;
                    q.surface = 0x40000000u + uint32_t(bodies_.size()) * 65536 + uint32_t(l);
                    q.outline = q.surface; q.shadow = node; q.group = base; q.skin = true;
                    if (hide) {
                        q.look.color = hide->base; q.look.hide = hide; q.look.shine = n.creature->shine;
                    } else if (layer.wear < 0) {
                        q.look.color = n.body->color("piel");
                        q.look.shine = 0.10;
                        q.look.paint = {n.body.get(), n.face ? n.face.get() : &calm, &k.face, &inks_.back(), int(b)};
                    } else {
                        q.look = wearLook(*n.body, n.body->wear[size_t(layer.wear)], layer.part);
                        q.look.keep = (q.look.pattern == Pattern::Hair || q.look.pattern == Pattern::Curls) && meshLines(n.body->wear[size_t(layer.wear)], k, layer);
                        q.look.combed = q.look.keep && fallOf(n.body->wear[size_t(layer.wear)], k, layer) != Fall::Mesh;
                        q.hard = layer.part >= 0;
                        if (!q.hard) { q.look.trims = trims[size_t(layer.wear)]; q.look.bone = int(b); }
                    }
                    own[b] = uint32_t(pieces_.size());
                    pieces_.push_back(q);
                }
                const uint32_t* v = &k.idx[t * 3];
                addTri(vp[v[0]], vp[v[1]], vp[v[2]], p.nrm[v[0]], p.nrm[v[1]], p.nrm[v[2]], k.pos[v[0]], k.pos[v[1]], k.pos[v[2]], own[b], true);
                if (n.castShadow) cast.push_back({p.pos[v[0]], p.pos[v[1]] - p.pos[v[0]], p.pos[v[2]] - p.pos[v[0]], node, base, own[b]});
            }
        }
    }
    // Recorta contra el plano cercano y proyecta.
    void addTri(const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& na, const Vec3& nb, const Vec3& nc,
                const Vec3& ra, const Vec3& rb, const Vec3& rc, uint32_t node, bool closed) {
        const Vec3 p[3] = {a, b, c}, n[3] = {na, nb, nc}, rest[3] = {ra, rb, rc};
        Vec3 op[4], on[4], os[4];
        int k = 0;
        for (int i = 0; i < 3; ++i) {
            const int j = (i + 1) % 3;
            const double di = -p[i].z - cam_.nearZ, dj = -p[j].z - cam_.nearZ;
            if (di >= 0) { op[k] = p[i]; os[k] = rest[i]; on[k++] = n[i]; }
            if ((di >= 0) != (dj >= 0)) {
                const double t = di / (di - dj);
                op[k] = p[i] + (p[j] - p[i]) * t;
                os[k] = rest[i] + (rest[j] - rest[i]) * t;
                on[k++] = n[i] + (n[j] - n[i]) * t;
            }
        }
        for (int i = 2; i < k; ++i) {
            const int v[3] = {0, i - 1, i};
            double x[3], y[3], d[3];
            ScreenTri t;
            for (int m = 0; m < 3; ++m) {
                const Vec3& q = op[v[m]];
                const double iw = cam_.ortho ? 1.0 : 1.0 / -q.z;
                x[m] = W_ * 0.5 + q.x * scale_ * iw;
                y[m] = H_ * 0.5 - q.y * scale_ * iw;
                d[m] = cam_.ortho ? q.z : iw;
                t.q[m] = iw;
                t.n[m] = on[v[m]];
                t.rest[m][0] = float(os[v[m]].x); t.rest[m][1] = float(os[v[m]].y); t.rest[m][2] = float(os[v[m]].z);
            }
            const double area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
            if (!(std::fabs(area) > 1e-9) || (closed && area > 0)) continue;
            for (int m = 0; m < 3; ++m) {
                const int r = (m + 1) % 3, s = (m + 2) % 3;
                t.a[m] = (y[r] - y[s]) / area;
                t.b[m] = (x[s] - x[r]) / area;
                t.c[m] = (x[r] * y[s] - x[s] * y[r]) / area;
            }
            t.da = t.a[0] * d[0] + t.a[1] * d[1] + t.a[2] * d[2];
            t.db = t.b[0] * d[0] + t.b[1] * d[1] + t.b[2] * d[2];
            t.dc = t.c[0] * d[0] + t.c[1] * d[1] + t.c[2] * d[2];
            t.x0 = std::min({x[0], x[1], x[2]}); t.x1 = std::max({x[0], x[1], x[2]});
            t.y0 = std::min({y[0], y[1], y[2]}); t.y1 = std::max({y[0], y[1], y[2]});
            t.node = node;
            if (t.x1 < -margin_ || t.x0 > W_ + margin_ || t.y1 < -margin_ || t.y0 > H_ + margin_) continue;
            tris_.push_back(t);
        }
    }
    double dist(float d) const { return cam_.ortho ? -double(d) : 1.0 / double(d); }
    Vec3 viewPoint(double x, double y, float d) const {
        const double z = dist(d), k = cam_.ortho ? 1.0 / scale_ : z / scale_;
        return {(x - W_ * 0.5) * k, (H_ * 0.5 - y) * k, -z};
    }

    void drawBand(Band& b, int row0, int row1, Image& im) const {
        const int y0 = row0 * ss_ - margin_, h = (row1 - row0) * ss_ + 2 * margin_;
        const int x0 = -margin_, w = W_ + 2 * margin_;
        const size_t count = size_t(w) * size_t(h);
        b.depth.assign(count, kFar);
        b.tri.assign(count, kNone);
        for (const uint32_t ti : bins_[size_t(row0 / kBand)]) {
            const ScreenTri& t = tris_[ti];
            const int xa = std::max(0, int(std::max(t.x0, -1e8)) - x0 - 1), xb = std::min(w - 1, int(std::min(t.x1, 1e8)) - x0 + 1);
            const int ya = std::max(0, int(std::max(t.y0, -1e8)) - y0 - 1), yb = std::min(h - 1, int(std::min(t.y1, 1e8)) - y0 + 1);
            for (int y = ya; y <= yb; ++y) {
                const double py = y + y0 + 0.5;
                const double e0 = t.b[0] * py + t.c[0], e1 = t.b[1] * py + t.c[1], e2 = t.b[2] * py + t.c[2];
                const double dy = t.db * py + t.dc;
                float* depth = &b.depth[size_t(y) * size_t(w)];
                uint32_t* tri = &b.tri[size_t(y) * size_t(w)];
                for (int x = xa; x <= xb; ++x) {
                    const double px = x + x0 + 0.5;
                    if (t.a[0] * px + e0 < 0 || t.a[1] * px + e1 < 0 || t.a[2] * px + e2 < 0) continue;
                    const float d = float(t.da * px + dy);
                    if (d > depth[x]) { depth[x] = d; tri[x] = ti; }
                }
            }
        }
        b.nrm.resize(count);
        for (size_t i = 0; i < count; ++i) {
            if (b.tri[i] == kNone) continue;
            const ScreenTri& t = tris_[b.tri[i]];
            const double px = double(i % size_t(w)) + x0 + 0.5, py = double(i / size_t(w)) + y0 + 0.5;
            Vec3 n;
            for (int k = 0; k < 3; ++k) n = n + t.n[k] * ((t.a[k] * px + t.b[k] * py + t.c[k]) * t.q[k]);
            n = normalized(n);
            const Vec3 back = cam_.ortho ? camWorld_.rotate({0, 0, 1}) : -camWorld_.rotate(viewPoint(px, py, b.depth[i]));
            if (pieces_[t.node].flat && dot(n, back) < 0) n = -n;
            b.nrm[i] = n;
        }
        b.ink.assign(count, 0);
        if (radius_ > 0) drawLines(b, x0, y0, w, h);
        if (soft_) lightGrid(b, row0 * ss_, row1 * ss_, x0, y0, w, h);
        else if (tiled()) shadowTiles(b, row0, row1, x0, y0, w);
        const int s2 = ss_ * ss_;
        for (int row = row0; row < row1; ++row) {
            uint8_t* out = &im.rgb[size_t(row) * size_t(im.width) * 3];
            for (int col = 0; col < im.width; ++col) shadeBlock(b, row, col, x0, y0, w, s2, out + col * 3);
        }
    }

    // Si entre dos píxeles vecinos va una línea, y con qué peso.
    bool edgeBetween(const Band& b, size_t i, size_t j, int x, int y, int xx, int yy, bool drawn, double& weight) const {
        const uint32_t ti = b.tri[i], tj = b.tri[j];
        bool edge = ti == kNone || tj == kNone;
        if (!edge) {
            const Piece &pi = pieces_[tris_[ti].node], &pj = pieces_[tris_[tj].node];
            const uint32_t ni = pi.surface, nj = pj.surface;
            const bool skin = ((pi.skin && !pi.hard) || pi.smooth) && ni == nj;
            edge = pi.outline != pj.outline;
            if (!edge && ni != nj && (!pi.inked || !pj.inked)) return false;       // pintado encima, como la raya de una calle
            if (!edge && ni == nj && !(drawn && pi.skin)) edge = dot(b.nrm[i], b.nrm[j]) < (skin ? skinCos_ : creaseCos_);
            if (!edge) {
                // Salto de profundidad: el vecino queda lejos de ambos planos tangentes.
                const Vec3 p = viewPoint(x + 0.5, y + 0.5, b.depth[i]);
                const Vec3 q = viewPoint(xx + 0.5, yy + 0.5, b.depth[j]) - p;
                const double gi = std::fabs(dot(q, camView_.rotate(b.nrm[i]))), gj = std::fabs(dot(q, camView_.rotate(b.nrm[j])));
                // Entre piezas distintas basta un plano: en la silueta, el de la
                // pieza cercana queda de canto y daría una línea intermitente.
                const double gap = ni == nj && !skin ? std::min(gi, gj) : std::max(gi, gj);
                const double least = (skin ? 0.004 : 0.01) * (cam_.ortho ? cam_.orthoHeight : -p.z);
                edge = gap > least;
                // Entre piezas unidas el salto crece poco a poco: la línea nace
                // fina en vez de aparecer a trozos.
                if (ni != nj || skin) weight = std::min(1.0, gap / least - 1);
                if (weight * std::max(drawn ? 2.0 : radius_, 1.0) < 0.5) edge = false;
            }
        }
        return edge;
    }
    void drawLines(Band& b, int x0, int y0, int w, int h) const {
        const auto stamp = [&](int x, int y, double weight) {
            double r = radius_ * weight;
            if (st_.lineWobble > 0) r *= 1 + st_.lineWobble * smoothNoise((x + x0) / (4 * pxPerMm_), (y + y0) / (4 * pxPerMm_));
            r = std::max(r, 0.5);
            const int k = int(r);
            for (int dy = std::max(-k, -y); dy <= std::min(k, h - 1 - y); ++dy) {
                const int s = int(std::sqrt(r * r - dy * dy));
                const int a = std::max(0, x - s), e = std::min(w - 1, x + s);
                uint8_t* row = &b.ink[size_t(y + dy) * size_t(w)];
                std::fill(row + a, row + e + 1, uint8_t(1));
            }
        };
        const auto test = [&](int x, int y, int xx, int yy) {
            const size_t i = size_t(y) * size_t(w) + size_t(x), j = size_t(yy) * size_t(w) + size_t(xx);
            const uint32_t ti = b.tri[i], tj = b.tri[j];
            if (ti == tj) return;
            double weight = 1;
            if (!edgeBetween(b, i, j, x + x0, y + y0, xx + x0, yy + y0, false, weight)) return;
            const uint32_t front = b.depth[i] >= b.depth[j] ? ti : tj;
            if (front != kNone && !pieces_[tris_[front].node].inked) return;
            // Se marca solo el lado cercano para que el grosor sea uniforme.
            if (b.depth[i] >= b.depth[j]) stamp(x, y, weight); else stamp(xx, yy, weight);
        };
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                if (x + 1 < w) test(x, y, x + 1, y);
                if (y + 1 < h) test(x, y, x, y + 1);
            }
    }

    bool tiled() const { return ss_ == 1 && rs_.shadowTile > 1 && st_.tone != Tone::None; }
    // Un bloque cuyas esquinas coinciden se resuelve entero con cuatro rayos.
    void shadowTiles(Band& b, int row0, int row1, int x0, int y0, int w) const {
        const int t = rs_.shadowTile, nx = (W_ + t - 1) / t, ny = (row1 - row0 + t - 1) / t;
        const size_t nl = lights_.size();
        b.tiles.assign(size_t(nx) * size_t(ny) * nl, -1);
        for (int ty = 0; ty < ny; ++ty)
            for (int tx = 0; tx < nx; ++tx) {
                const int xs[2] = {tx * t, std::min(tx * t + t, W_) - 1}, ys[2] = {row0 + ty * t, std::min(row0 + ty * t + t, row1) - 1};
                size_t c[4];
                bool same = true;
                for (int k = 0; k < 4; ++k) {
                    c[k] = size_t(ys[k >> 1] - y0) * size_t(w) + size_t(xs[k & 1] - x0);
                    same &= b.tri[c[k]] != kNone && b.tri[c[0]] != kNone && pieces_[tris_[b.tri[c[k]]].node].surface == pieces_[tris_[b.tri[c[0]]].node].surface;
                    if (!same) break;
                }
                if (!same) continue;
                for (size_t l = 0; l < nl; ++l) {
                    if (!lights_[l].shadows) continue;
                    int n = 0;
                    for (int k = 0; k < 4; ++k) n += shadowed(b, c[k], xs[k & 1] + 0.5, ys[k >> 1] + 0.5, lights_[l]);
                    if (n == 0 || n == 4) b.tiles[(size_t(ty) * size_t(nx) + size_t(tx)) * nl + l] = n == 4;
                }
            }
    }
    bool shadowed(const Band& b, size_t i, double px, double py, const Sun& s) const {
        const Vec3 p = camWorld_.point(viewPoint(px, py, b.depth[i]));
        const Piece& q = pieces_[tris_[b.tri[i]].node];
        return q.skin || q.smooth ? bvh_.blocked(p + b.nrm[i] * (q.skin ? 0.004 : q.off), s.dir, q.shadow, q.group, q.own) : bvh_.blocked(p, s.dir, q.shadow);
    }
    void shadeBlock(const Band& b, int row, int col, int x0, int y0, int w, int s2, uint8_t* out) const {
        int sum[3] = {0, 0, 0};
        const int bx = col * ss_, by = row * ss_;
        const auto at = [&](int x, int y) { return size_t(y - y0) * size_t(w) + size_t(x - x0); };
        // Si las cuatro esquinas del píxel coinciden, un resultado sirve para todo él.
        const bool shade = st_.tone != Tone::None;
        const int e = ss_ - 1;
        const size_t corner[4] = {at(bx, by), at(bx + e, by), at(bx, by + e), at(bx + e, by + e)};
        bool same = true;
        for (const size_t c : corner)
            same &= b.tri[c] != kNone && b.tri[corner[0]] != kNone && pieces_[tris_[b.tri[c]].node].surface == pieces_[tris_[b.tri[corner[0]]].node].surface;
        int known[8];
        for (size_t l = 0; l < lights_.size() && l < 8; ++l) {
            known[l] = -1;
            if (!shade || soft_ || !lights_[l].shadows) continue;
            if (tiled()) {
                const int t = rs_.shadowTile, nx = (W_ + t - 1) / t;
                known[l] = b.tiles[(size_t(row % kBand / t) * size_t(nx) + size_t(col / t)) * lights_.size() + l];
                continue;
            }
            if (!same || ss_ == 1) continue;  // con una muestra basta un rayo por píxel
            int n = 0;
            for (int c = 0; c < 4; ++c) n += shadowed(b, corner[c], bx + (c & 1) * e + 0.5, by + (c >> 1) * e + 0.5, lights_[l]);
            if (n == 0 || n == 4) known[l] = n == 4;
        }
        for (int y = by; y < by + ss_; ++y)
            for (int x = bx; x < bx + ss_; ++x) {
                const size_t i = at(x, y);
                double c[3];
                double own = 0;                      // 1: iluminado por una lámpara, la noche no lo oscurece
                if (b.ink[i]) set(c, st_.ink);
                else if (b.tri[i] == kNone) {
                    sky(x, y, c);
                    if (rs_.sky && ss_ == 1 && st_.tone == Tone::Cel && st_.background) (*rs_.sky)[size_t(row) * size_t(rs_.width) + size_t(col)] = 1;
                }
                else {
                    const ScreenTri& t = tris_[b.tri[i]];
                    const Piece& q = pieces_[t.node];
                    const Vec3 rest = restPoint(t, x + 0.5, y + 0.5);
                    Surface m = surface(b, i, q, rest);
                    if (air_) ground(b, i, x, y, q, m);
                    if (q.unlit) { set(c, m.color); finish(c, 1.0, x, y); own = scene_.lamps ? 1 : 0; }
                    else if (soft_) { glowing(b, i, x, y, x0, y0, w, int(b.tri.size() / size_t(w)), q, m, c, &own); finish(c, 1.0, x, y); }
                    else {
                    double light = ambient_;
                    if (shade)
                        for (size_t l = 0; l < lights_.size(); ++l) {
                            const double nl = dot(m.normal, lights_[l].dir);
                            if (nl <= 0) continue;
                            if (lights_[l].shadows) {
                                const int k = l < 8 ? known[l] : -1;
                                if (k == 1 || (k < 0 && shadowed(b, i, x + 0.5, y + 0.5, lights_[l]))) continue;
                            }
                            light += nl * lights_[l].intensity;
                            if (m.shine > 0.25 && st_.tone == Tone::Cel) {  // brillo de tinta plana
                                const Vec3 back = normalized(cam_.ortho ? camWorld_.rotate({0, 0, 1}) : -camWorld_.rotate(viewPoint(x + 0.5, y + 0.5, b.depth[i])));
                                if (dot(normalized(back + lights_[l].dir), m.normal) > 1 - 0.05 * m.shine) m.color = lighter(m.color, 0.55);
                            }
                        }
                    double lamp[3] = {0, 0, 0};
                    if (!bulbs_.empty() && shade) {       // tinta plana: la luz de una lámpara, en tres escalones
                        lampsAt(camWorld_.point(viewPoint(x + 0.5, y + 0.5, b.depth[i])) + b.nrm[i] * (q.skin ? 0.005 : std::max(q.off, 0.002)), m.normal, q, 1, lamp);
                        const double most = std::max({lamp[0], lamp[1], lamp[2]}), flat_ = std::floor(std::min(most, 1.0) * 3 + 0.35) / 3;
                        // El tono lo da la lámpara que más pesa, también por escalones, para no llenar el dibujo de colores.
                        for (double& v : lamp) v = most > 0 ? flat_ * std::floor(v / most * 5 + 0.5) / 5 : 0;
                        if (st_.tone != Tone::Cel) light += std::max({lamp[0], lamp[1], lamp[2]});
                    }
                    tone(m.color, std::min(light, 1.0), x, y, c);
                    if (st_.tone == Tone::Cel && lamp[0] + lamp[1] + lamp[2] > 0) {
                        double a[3];
                        set(a, m.color);
                        own = std::max({lamp[0], lamp[1], lamp[2]});
                        for (int k = 0; k < 3; ++k) c[k] = std::min(1.0, c[k] * (1 - 0.35 * own) + a[k] * lamp[k] * 0.9);
                        if (!st_.color) c[0] = c[1] = c[2] = c[0] * 0.299 + c[1] * 0.587 + c[2] * 0.114;
                    }
                    }
                }
                if ((air_ || !bulbs_.empty()) && !b.ink[i] && st_.tone == Tone::Cel) {
                    if (soft_ && b.tri[i] != kNone) mirror(b, i, x, y, pieces_[tris_[b.tri[i]].node], c);
                    veil(&b, i, x, y, c, own);
                    if (soft_ && !bulbs_.empty()) halos(b.tri[i] == kNone ? 1e9 : -viewPoint(x + 0.5, y + 0.5, b.depth[i]).z, x + 0.5, y + 0.5, c);
                    if (!st_.color) c[0] = c[1] = c[2] = c[0] * 0.299 + c[1] * 0.587 + c[2] * 0.114;
                } else if (air_ && b.ink[i] && fog_ > 0 && st_.tone == Tone::Cel) veil(&b, i, x, y, c);
                for (int k = 0; k < 3; ++k) sum[k] += int(c[k] * 255 + 0.5);
            }
        for (int k = 0; k < 3; ++k) out[k] = uint8_t((sum[k] + s2 / 2) / s2);
        const size_t i = at(bx + ss_ / 2, by + ss_ / 2);
        falling(b.tri[i] == kNone ? 1e9 : -viewPoint(bx + ss_ / 2 + 0.5, by + ss_ / 2 + 0.5, b.depth[i]).z, col, row, out);
    }
    // Lluvia o nieve delante de un píxel ya terminado.
    void falling(double away, int col, int row, uint8_t* out) const {
        const bool lines = st_.tone == Tone::None || pen();
        if (!air_ || !(st_.background || lines) || !(scene_.weather.rain > 0 || scene_.weather.snow > 0)) return;
        double a = drops(away, col, row);
        if (rs_.sky) {          // por zonas: o hay gota o no la hay, siempre del mismo color
            if (a < 0.30) return;
            if (st_.tone == Tone::Cel && !lines) {
                const Color k = dropTone(scene_, st_);
                out[0] = k.r; out[1] = k.g; out[2] = k.b;
                (*rs_.sky)[size_t(row) * size_t(rs_.width) + size_t(col)] = 0;
                return;
            }
            a = 1;
        }
        if (!(a > 0)) return;
        // Tinta plana: un solo tono claro, para que el PDF siga siendo de contornos.
        double z[3];
        if (st_.tone == Tone::Cel && !lines) { set(z, low_); for (double& v : z) v = soft_ ? 0.45 + 0.55 * v : 0.35 + 0.65 * v; if (!st_.color) z[0] = z[1] = z[2] = z[0] * 0.299 + z[1] * 0.587 + z[2] * 0.114; }
        else set(z, lines ? st_.ink : st_.paper);                                // en los de solo línea, trazos de tinta
        for (int k = 0; k < 3; ++k) out[k] = uint8_t(out[k] + (z[k] * 255 - out[k]) * a * (lines ? 0.45 : 1) + 0.5);
        if (rs_.sky) (*rs_.sky)[size_t(row) * size_t(rs_.width) + size_t(col)] = 0;
    }
    static Color lighter(Color c, double t) {
        const auto up = [&](uint8_t v) { return uint8_t(v + (255 - v) * t); };
        return {up(c.r), up(c.g), up(c.b)};
    }
    Vec3 restPoint(const ScreenTri& t, double px, double py) const {
        double k[3], sum = 0;
        for (int i = 0; i < 3; ++i) sum += k[i] = (t.a[i] * px + t.b[i] * py + t.c[i]) * t.q[i];
        Vec3 r;
        for (int i = 0; i < 3; ++i) r = r + Vec3{double(t.rest[i][0]), double(t.rest[i][1]), double(t.rest[i][2])} * (k[i] / sum);
        return r;
    }
    // Color y normal del punto con su dibujo: rasgos de la cara, ladrillo, tela...
    Surface surface(const Band& b, size_t i, const Piece& q, const Vec3& rest) const {
        Surface m{q.look.color, b.nrm[i], q.look.shine, 0};
        if (!q.look.busy() || st_.tone == Tone::None) return m;
        const double foot = (cam_.ortho ? 1.0 : dist(b.depth[i])) / scale_;   // metros por muestra
        if (q.look.paint.body) paintSkin(q.look.paint, rest, foot * ss_, soft_, m);
        else if (q.look.hide) paintHide(*q.look.hide, rest, b.nrm[i], foot * ss_, soft_, m);
        else if (st_.texture || isPrint(q.look.pattern)) {
            const Vec3 local = q.skin ? b.nrm[i] : q.toLocal.rotate(b.nrm[i]);
            Vec3 bent = local;
            paintPattern(q.look, rest, local, foot * ss_, soft_, m, bent);
            if (soft_ && !(bent == local)) m.normal = normalized(b.nrm[i] + (q.skin ? bent - local : q.toLocal.rigidInverse().rotate(bent - local)));
        }
        if (q.look.trims) paintTrims(q.look, rest, foot * ss_, soft_, m);
        return m;
    }
    Glow lightAt(const Band& b, size_t i, double px, double py) const {
        const Piece& q = pieces_[tris_[b.tri[i]].node];
        const Vec3 n = b.nrm[i], p = camWorld_.point(viewPoint(px, py, b.depth[i])) + n * (q.skin ? 0.005 : q.off);
        Glow g{{1, 1, 1, 1}, 1};
        const auto frame = [](const Vec3& z, Vec3& u, Vec3& v) { u = normalized(cross(std::fabs(z.z) < 0.9 ? Vec3{0, 0, 1} : Vec3{1, 0, 0}, z)); v = cross(z, u); };
        Vec3 u, v;
        for (size_t l = 0; l < std::min<size_t>(lights_.size(), 4); ++l) {
            if (!lights_[l].shadows || dot(n, lights_[l].dir) <= -0.15) continue;
            frame(lights_[l].dir, u, v);
            const int kRays = rs_.draft ? 3 : 8;
            const double size = rad(softSun_) / 2;
            int hit = 0;
            for (int k = 0; k < kRays; ++k) {  // espiral: reparte los rayos por el disco del sol
                const auto [s, c] = det::sincos(k * 2.399963229728653);
                const double r = size * std::sqrt((k + 0.5) / kRays);
                hit += bvh_.blocked(p, normalized(lights_[l].dir + u * (r * c) + v * (r * s)), q.shadow, q.group, q.own);
            }
            g.open[l] = float(1 - double(hit) / kRays);
        }
        if (st_.occlusion > 0) {
            frame(n, u, v);
            const int kRays = rs_.draft ? 4 : 10;
            double seen = 0;
            for (int k = 0; k < kRays; ++k) {
                const auto [s, c] = det::sincos(k * 2.399963229728653 + 0.7);
                const double r2 = (k + 0.5) / kRays, r = std::sqrt(r2), z = std::sqrt(1 - r2);
                const Vec3 d = u * (r * c) + v * (r * s) + n * z;
                const auto free = [&](double most) { return !bvh_.blocked(p, d, q.shadow, q.group, q.own, most) && !walls_.blocked(p, d, q.shadow, q.group, q.own, most); };
                seen += free(0.35) ? (free(2.5) ? 1.0 : 0.6) : 0.0;
            }
            g.air = float(1 - st_.occlusion * (1 - seen / kRays));
        }
        if (!bulbs_.empty()) { double l[3] = {0, 0, 0}; lampsAt(p, n, q, 4, l); for (int k = 0; k < 3; ++k) g.lamp[k] = float(l[k]); }
        return g;
    }
    // La luz suave cambia despacio: se calcula en una rejilla fija a la imagen.
    void lightGrid(Band& b, int top, int bottom, int x0, int y0, int w, int h) const {
        const int g0 = top / grid_, g1 = bottom / grid_ + 1, nx = W_ / grid_ + 2;
        b.glow.assign(size_t(nx) * size_t(g1 - g0 + 1), Glow{{-1, 0, 0, 0}, 0});
        for (int gy = g0; gy <= g1; ++gy)
            for (int gx = 0; gx < nx; ++gx) {
                const int x = gx * grid_ - x0, y = gy * grid_ - y0;
                if (x < 0 || y < 0 || x >= w || y >= h) continue;
                const size_t i = size_t(y) * size_t(w) + size_t(x);
                if (b.tri[i] == kNone || pieces_[tris_[b.tri[i]].node].unlit) continue;
                b.glow[size_t(gy - g0) * size_t(nx) + size_t(gx)] = lightAt(b, i, gx * grid_ + 0.5, gy * grid_ + 0.5);
            }
    }
    void glowing(const Band& b, size_t i, int x, int y, int x0, int y0, int w, int h, const Piece& q, const Surface& m, double* c, double* own) const {
        const int top = (y / ss_ / kBand) * kBand * ss_, g0 = top / grid_, nx = W_ / grid_ + 2;
        const int gx = x / grid_, gy = y / grid_;
        const double fx = double(x - gx * grid_) / grid_, fy = double(y - gy * grid_) / grid_;
        Glow g{{0, 0, 0, 0}, 0};
        double sum = 0;
        const Vec3 here = viewPoint(x + 0.5, y + 0.5, b.depth[i]), nv = camWorld_.rigidInverse().rotate(b.nrm[i]);
        for (int k = 0; k < 4; ++k) {
            const int cx = gx + (k & 1), cy = gy + (k >> 1), px = cx * grid_ - x0, py = cy * grid_ - y0;
            if (px < 0 || py < 0 || px >= w || py >= h) continue;
            const Glow& a = b.glow[size_t(cy - g0) * size_t(nx) + size_t(cx)];
            if (a.open[0] < 0) continue;
            const size_t j = size_t(py) * size_t(w) + size_t(px);
            const Piece& o = pieces_[tris_[b.tri[j]].node];
            if (o.surface != q.surface || dot(b.nrm[i], b.nrm[j]) < 0.8) continue;
            const Vec3 d = viewPoint(cx * grid_ + 0.5, cy * grid_ + 0.5, b.depth[j]) - here;
            if (std::fabs(dot(d, nv)) > 0.012 * -here.z + 0.004) continue;
            const double e = ((k & 1) ? fx : 1 - fx) * ((k >> 1) ? fy : 1 - fy) + 1e-4;
            for (int l = 0; l < 4; ++l) g.open[l] += float(e) * a.open[l];
            g.air += float(e) * a.air;
            for (int l = 0; l < 3; ++l) g.lamp[l] += float(e) * a.lamp[l];
            sum += e;
        }
        if (sum > 0.05) { for (float& v : g.open) v = float(double(v) / sum); g.air = float(double(g.air) / sum); for (float& v : g.lamp) v = float(double(v) / sum); }
        else g = lightAt(b, i, x + 0.5, y + 0.5);

        // Cuentas en luz lineal aproximada (cuadrado) y vuelta con raíz.
        double a[3], top3[3], low[3];
        set(a, m.color); set(top3, top_); set(low, low_);
        for (double& v : a) v *= v;
        const Vec3 n = m.normal;
        const Vec3 back = normalized(cam_.ortho ? camWorld_.rotate({0, 0, 1}) : -camWorld_.rotate(here));
        const bool flesh = q.look.paint.body != nullptr;
        const double up = q.indoor ? 0.85 + 0.15 * n.z : 0.5 + 0.5 * n.z, metal = std::max(0.0, m.shine - 0.6) / 0.4;
        static const double warm[3] = {1.0, 0.95, 0.86}, ground[3] = {0.40, 0.35, 0.30};
        double lit[3], spec = 0;
        const double bright = std::max({double(g.lamp[0]), double(g.lamp[1]), double(g.lamp[2])});
        *own = std::min(1.0, std::max(bright * 2.2, m.glow));
        for (int k = 0; k < 3; ++k) {
            const double air = (0.45 * top3[k] * top3[k] + 0.55 * low[k] * low[k]) * up + ground[k] * (1 - up);
            lit[k] = ambient_ * 2.4 * air * double(g.air) * (flesh ? (k == 0 ? 1.10 : k == 1 ? 0.98 : 0.94) : 1) + (bright > 0 ? double(g.lamp[k]) : 0);
        }
        for (size_t l = 0; l < lights_.size(); ++l) {
            const double nl = dot(n, lights_[l].dir), open = l < 4 ? double(g.open[l]) : 1;
            const double soft = flesh ? std::max(0.0, (nl + 0.18) / 1.18) : std::max(0.0, nl);
            for (int k = 0; k < 3; ++k) {
                double d = soft;
                if (flesh && k) d = std::max(0.0, nl) * 0.6 + soft * 0.4;     // la piel deja pasar el rojo en la penumbra
                lit[k] += 1.05 * warm[k] * d * open * lights_[l].intensity;
            }
            double s = std::max(0.0, dot(normalized(back + lights_[l].dir), n));
            const int turns = m.shine > 0.6 ? 6 : m.shine > 0.3 ? 5 : 4;
            for (int k = 0; k < turns; ++k) s *= s;
            spec += s * open * (nl > 0 ? 1 : 0) * m.shine * (0.55 + 1.6 * metal) * st_.gloss;
        }
        const double rim = 1 - std::max(0.0, dot(back, n)), fres = rim * rim * rim * rim;
        const Vec3 r = n * (2 * dot(n, back)) - back;
        for (int k = 0; k < 3; ++k) {
            double v = a[k] * lit[k] * (1 - 0.75 * metal);
            // Reflejo del cielo y del suelo, con el horizonte oscuro que delata al metal.
            const double horizon = std::clamp(r.z * 4 + 0.35, 0.0, 1.0), sky = low[k] * low[k] + (top3[k] * top3[k] - low[k] * low[k]) * std::clamp(r.z, 0.0, 1.0);
            const double env = (ground[k] * 0.35 * (1 - horizon) + sky * horizon) * (0.35 + 0.65 * double(g.air));
            v += env * (metal * 0.95 * (0.25 + 0.75 * a[k]) + fres * 0.30 * m.shine) * std::min(1.0, st_.gloss);
            v += spec * (metal > 0 ? 0.5 + 0.5 * a[k] : 1) * warm[k] + m.glow * a[k];
            v = v > 0.7 ? 0.7 + 0.3 * (v - 0.7) / (v - 0.7 + 0.3) : v;          // comprime las luces altas
            if (st_.haze > 0) {
                const double t = -here.z / st_.haze;
                double f = t * t / (1 + t * t);
                if (q.look.pattern == Pattern::Mount) f *= 0.45;                 // una montaña siempre está lejos: que no se borre
                v += (low[k] * low[k] - v) * f;
            }
            c[k] = std::sqrt(std::clamp(v, 0.0, 1.0));
        }
    }
    // Suelo mojado y nieve posada: solo en lo que mira hacia arriba.
    void ground(const Band& b, size_t i, int x, int y, const Piece& q, Surface& m) const {
        const Weather& w = scene_.weather;
        const Vec3 n = b.nrm[i];
        if (w.snow > 0 && !q.look.paint.body && n.z > 0.35 && !q.unlit) {
            const Vec3 p = camWorld_.point(viewPoint(x + 0.5, y + 0.5, b.depth[i]));
            const double k = (n.z - 0.45 + 0.30 * noise3(p * 1.7) + 0.12 * noise3(p * 7)) * 3 + (w.snow - 0.4) * 1.6;
            if (k > 0 && !bvh_.blocked(p + n * std::max(q.off, 0.01), {0, 0, 1}, q.shadow, q.group, q.own)) {
                const double t = soft_ ? std::min(1.0, k * 1.4) : k > 0.5 ? 1 : 0;
                const auto mix = [&](uint8_t v, int to) { return uint8_t(v + (to - v) * t); };
                m.color = {mix(m.color.r, 243), mix(m.color.g, 246), mix(m.color.b, 252)};
                m.shine *= 1 - t;
            }
        }
        if (wet_ <= 0 || q.look.paint.body || q.unlit) return;
        const double up = std::clamp((n.z - 0.55) * 2.6, 0.0, 1.0), dark = 1 - wet_ * (0.12 + 0.24 * up);
        m.color = {uint8_t(m.color.r * dark), uint8_t(m.color.g * dark), uint8_t(m.color.b * dark)};
        if (soft_ && !q.skin) m.shine = std::max(m.shine, wet_ * (0.22 + 0.30 * up));
        if (n.z < 0.97 || q.skin || q.smooth) return;
        const Vec3 v = viewPoint(x + 0.5, y + 0.5, b.depth[i]);
        if (-v.z > 22) return;
        // Salpicaduras: un anillo pequeño donde cae cada gota.
        const Vec3 p = camWorld_.point(v);
        const double g = 0.19, cx = std::floor(p.x / g), cy = std::floor(p.y / g);
        const uint32_t h = hash2(int(cx), int(cy) * 3 + 1);
        if (h % 1000 > wet_ * 330) return;
        const double ox = p.x / g - cx - 0.35 - 0.3 * double((h >> 10) & 255) / 255, oy = p.y / g - cy - 0.35 - 0.3 * double((h >> 18) & 255) / 255;
        const double r = std::sqrt(ox * ox + oy * oy) * g, want = 0.015 + 0.030 * double((h >> 5) & 31) / 31;
        if (std::fabs(r - want) < 0.0045) m.color = lighter(m.color, 0.5);
    }
    // Reflejo borroso del entorno en un charco o en el suelo mojado.
    void mirror(const Band& b, size_t i, int x, int y, const Piece& q, double* c) const {
        const Vec3 n = b.nrm[i];
        if (wet_ <= 0 || q.skin || q.smooth || n.z < 0.94) return;
        const Vec3 v = viewPoint(x + 0.5, y + 0.5, b.depth[i]), p = camWorld_.point(v), look = normalized(camWorld_.rotate(v));
        const double puddle = std::clamp((noise3(p * 0.55) + 0.45 * noise3(p * 1.6) + 0.55 * wet_ - 0.30) * 4, 0.0, 1.0);
        const double rim = 1 - std::max(0.0, -dot(look, n)), f = (0.10 + 0.72 * rim * rim * rim) * (0.35 + 0.65 * puddle) * wet_;
        if (f < 0.02) return;
        const double rough = 0.006 + 0.05 * (1 - puddle);
        const uint32_t h = hash2(x * 7 + 3, y * 5 + 1);
        const Vec3 bump{rough * (double(h & 1023) / 511.5 - 1) + 0.010 * noise3(p * 9), rough * (double((h >> 10) & 1023) / 511.5 - 1) + 0.010 * noise3(p * 9 + Vec3{4, 0, 0}), 0};
        const Vec3 m = normalized(n + bump);
        Vec3 d = look - m * (2 * dot(look, m));
        if (d.z < 0.01) d = normalized({d.x, d.y, 0.01});
        double r[3], z[3];
        const Bvh::Tri* hit = nullptr;
        double at = 0;
        set(z, low_);
        if (bvh_.blocked(p + n * 0.002, d, q.shadow, kNone, 1e-5, 120, &hit, &at)) {
            const Bvh::Tri& t = *hit;
            const Piece& o = pieces_[t.piece];
            Vec3 k = normalized(cross(t.e1, t.e2));
            if (dot(k, d) > 0) k = -k;
            double light = ambient_ * 1.3;
            for (const Sun& s : lights_) light += 0.8 * std::max(0.0, dot(k, s.dir)) * s.intensity;
            set(r, o.look.lit > 0 ? Color{255, 214, 138} : o.look.color);
            for (double& u : r) u *= o.unlit || o.look.lit > 0 ? 1.0 : std::min(1.0, std::sqrt(light));
            if (fog_ > 0) { const double g = at / fog_, e = g * g / (1 + g * g); for (int j = 0; j < 3; ++j) r[j] += (z[j] - r[j]) * e; }
        } else {
            double t3[3];
            set(t3, top_);
            for (int j = 0; j < 3; ++j) r[j] = z[j] + (t3[j] - z[j]) * std::sqrt(std::clamp(d.z * 1.5, 0.0, 1.0));
        }
        for (int j = 0; j < 3; ++j) c[j] += (r[j] - c[j]) * f;
        for (const Bulb& u : bulbs_) {                     // reguero de luz de cada lámpara en el suelo mojado
            const Vec3 e = u.pos - p;
            const double l = length(e);
            if (l > u.reach * 2.2 || (u.cosOut > -1.5 && dot(e, u.dir) > 0)) continue;
            double s = std::max(0.0, dot(d, e * (1 / l)));
            for (int j = 0; j < 7; ++j) s *= s;
            if (s > 0.01) for (int j = 0; j < 3; ++j) c[j] += std::sqrt(u.rgb[j]) * s * wet_ * (0.25 + 0.55 * puddle) * std::min(1.0, u.power) * std::max(0.0, 1 - l / (u.reach * 2.2));
        }
        for (int j = 0; j < 3; ++j) c[j] = std::min(c[j], 1.0);
    }
    // Aire: niebla con la distancia, luz de noche, y las gotas o copos que hay por delante.
    void veil(const Band* b, size_t i, int x, int y, double* c, double own = 0) const {
        double away = 1e9;
        if (b && b->tri[i] != kNone) {
            away = -viewPoint(x + 0.5, y + 0.5, b->depth[i]).z;
        }
        veilAt(away, c, own);
    }
    void veilAt(double away, double* c, double own) const {
        const Weather& w = scene_.weather;
        double z[3];
        if (away < 1e9) {
            if (fog_ > 0) {
                const double t = away / fog_;
                double f = t * t / (1 + t * t);
                // En vectores, por pasos tan finos que no se ven: cada color es una zona.
                if (!soft_ && rs_.sky) f = std::floor(f * 40 + 0.5) / 40;
                set(z, low_);
                for (int k = 0; k < 3; ++k) c[k] += (z[k] - c[k]) * f;
            }
        }
        if (w.night > 0 && away < 1e9) { static const double blue[3] = {0.42, 0.52, 0.80}; for (int k = 0; k < 3; ++k) c[k] *= 1 - w.night * (1 - own) * (1 - blue[k]) * 0.85; }
    }
    double drops(double depth, int col, int row) const {   // 0..1 en un píxel de la imagen final
        const Weather& w = scene_.weather;
        const double u = double(rs_.height) / 100, px = col + 0.5, py = row + 0.5;   // en centésimas del alto
        double sum = 0;
        if (w.rain > 0) {
            static const double away[4] = {1.2, 3.5, 9, 20}, wide[4] = {0.22, 0.13, 0.085, 0.06}, tall[4] = {15, 9, 5.5, 3.4}, lane[4] = {3.4, 1.5, 0.8, 0.5}, much[4] = {0.10, 0.22, 0.34, 0.42};
            for (int l = 0; l < 4; ++l) {
                if (depth < away[l]) break;
                const double slant = 0.05 * (hash2(l, 5) % 100 / 100.0 - 0.5), fx = fall_.x + slant * fall_.y, fy = fall_.y - slant * fall_.x;
                const double along = (px * fx + py * fy) / u, across = (px * fy - py * fx) / u, g = lane[l], c0 = std::floor(across / g), len = tall[l] * fall_.z;
                for (int j = -1; j <= 1; ++j) {
                    const uint32_t a = hash2(int(c0) + j, l * 131 + 7);
                    const double shift = double(a & 1023) / 1023 * len * 3, cell = std::floor((along + shift) / (len * 1.6)), v = along + shift - cell * len * 1.6;
                    const uint32_t h = hash2(int(c0) + j + l * 977, int(cell) * 17 + 3);
                    if (h % 1000 > 1000 * much[l] * (0.35 + 1.1 * w.rain)) continue;
                    const double size = 0.55 + 0.45 * double((h >> 10) & 255) / 255, end = len * size;
                    if (v > end) continue;
                    const double at = (c0 + j + 0.15 + 0.7 * double((h >> 18) & 255) / 255) * g, half = wide[l] * size * (0.35 + 0.65 * v / end) * 0.5;
                    const double cover = std::clamp((half - std::fabs(across - at)) * u + 0.5, 0.0, std::min(1.0, 2 * half * u));
                    sum = std::max(sum, cover * (0.78 - 0.08 * l) * (soft_ ? std::min(1.0, v / end * 2) : 1));
                }
            }
        }
        if (w.snow > 0) {
            static const double away[4] = {1.0, 3, 8, 18}, big[4] = {0.95, 0.50, 0.30, 0.18}, lane[4] = {9, 4.2, 2.3, 1.4}, much[4] = {0.35, 0.5, 0.6, 0.7};
            for (int l = 0; l < 4; ++l) {
                if (depth < away[l]) break;
                const double g = lane[l], a = (px + py * w.wind * 0.6) / u / g + l * 3.7, e = py / u / g + l * 1.3;
                for (int j = -1; j <= 1; ++j) for (int k = -1; k <= 1; ++k) {
                    const int cx = int(std::floor(a)) + j, cy = int(std::floor(e)) + k;
                    const uint32_t h = hash2(cx + l * 389, cy * 3 + 11);
                    if (h % 1000 > 1000 * much[l] * (0.3 + 0.9 * w.snow)) continue;
                    const double ox = a - cx - double((h >> 10) & 255) / 255, oy = e - cy - double((h >> 18) & 255) / 255, r = big[l] * (0.5 + 0.5 * double((h >> 5) & 31) / 31) / 2;
                    const double d = std::sqrt(ox * ox + oy * oy) * g;
                    sum = std::max(sum, soft_ ? std::clamp((r - d) / (r * 0.6), 0.0, 1.0) * 0.92 : std::clamp((r - d) * u + 0.5, 0.0, 1.0));
                }
            }
        }
        return soft_ ? sum : sum > 0.22 ? 1 : 0;
    }
    static void set(double* c, Color k) { c[0] = k.r / 255.0; c[1] = k.g / 255.0; c[2] = k.b / 255.0; }
    void sky(int x, int y, double* c) const {
        if (!st_.background || st_.tone == Tone::None) { set(c, st_.paper); return; }
        double a[3], z[3];
        set(a, top_); set(z, low_);
        const double t = (y + 0.5) / H_, grey = air_ ? overcast(scene_.weather) : 0;
        for (int k = 0; k < 3; ++k) c[k] = a[k] + (z[k] - a[k]) * t;
        if (st_.clouds && !cam_.ortho) {  // capa de nubes a altura fija, vista en la dirección del rayo
            const Vec3 d = normalized(camWorld_.rotate(viewPoint(x + 0.5, y + 0.5, 1.0f)));
            const double up = std::clamp(d.z * 1.5, 0.0, 1.0);
            for (int k = 0; k < 3; ++k) c[k] = z[k] + (a[k] - z[k]) * std::sqrt(up);
            if (d.z > 0.02) {
                const double f = cloud(d.x / (d.z + 0.10), d.y / (d.z + 0.10)) * std::min(1.0, d.z * 8) * (1 - grey);
                const double day = 1 - 0.95 * (air_ ? scene_.weather.night : 0);
                for (int k = 0; k < 3; ++k) c[k] += (std::min(1.0, z[k] * (1 - 0.65 * day) + 0.67 * day) - c[k]) * f;
                if (grey > 0) {                                         // techo de nubes con vetas oscuras
                    const double v = noise3(Vec3{d.x, d.y, 0.3} * (2.2 / (d.z + 0.16))) + 0.5 * noise3(Vec3{d.x, d.y, 0.9} * (5 / (d.z + 0.16)));
                    for (int k = 0; k < 3; ++k) c[k] *= 1 + 0.16 * grey * v * std::min(1.0, d.z * 5);
                }
            }
        }
        finish(c, 1.0, x, y);
    }
    void tone(Color albedo, double light, int x, int y, double* c) const {
        set(c, albedo);
        double lv = light;
        if (st_.bands > 1) lv = std::min(double(st_.bands - 1), std::floor(light * st_.bands * 1.25)) / (st_.bands - 1);
        else if (st_.bands == 1) lv = 1;
        if (st_.tone == Tone::Cel) {
            double t[3];
            set(t, st_.shadowTint);
            for (int k = 0; k < 3; ++k) c[k] *= t[k] + (1 - t[k]) * lv;
        }
        finish(c, lv, x, y);
    }
    // Último paso según el estilo: gris, trama de puntos o tinta plana.
    void finish(double* c, double lv, int x, int y) const {
        if (st_.color && st_.tone == Tone::Cel) return;
        const double g = c[0] * 0.299 + c[1] * 0.587 + c[2] * 0.114;
        double v = g;
        if (st_.tone == Tone::None) { set(c, st_.paper); return; }
        if (st_.tone == Tone::Ink) v = g * lv < st_.inkThreshold ? 0 : 1;
        if (st_.tone == Tone::Dots) {
            // Retícula a 45 grados; el nivel se cuantiza en pasos de tinta.
            const double k = 0.7071067811865476 * dotStep_;
            const double s = 0.5 + 0.25 * (det::cos((x + y) * k) + det::cos((x - y) * k));
            const double ink = std::floor((1 - g * (0.45 + 0.55 * lv)) * 6 + 0.5) / 6;
            v = ink > 0.17 && s > 1 - ink ? 0 : 1;
        }
        if (st_.tone == Tone::Cel) { c[0] = c[1] = c[2] = v; return; }
        set(c, v > 0.5 ? st_.paper : st_.ink);
    }

#include "drawn.inl"

    const Scene& scene_;
    const Camera& cam_;
    const Style& st_;
    const RenderSettings& rs_;
    int ss_, W_, H_, margin_;
    double scale_, pxPerMm_, radius_, creaseCos_, skinCos_, dotStep_, ambient_, sun_ = 1, softSun_ = 0, fog_ = 0, wet_ = 0;
    Color top_, low_;
    Vec3 fall_;
    bool air_ = false;
    bool soft_ = false;
    int grid_ = 0;
    std::vector<Piece> pieces_;
    std::deque<PosedSkin> bodies_;
    std::deque<std::vector<Ink>> inks_;
    Mat4 camWorld_, camView_;
    std::vector<uint32_t> roots_;      // nodo de cada cuerpo
    double u_ = 1;                     // unidad del pincel, en muestras
    Pt light2_;                        // hacia la luz, en la imagen
    std::vector<Sun> lights_;
    Shade walls_;                      // paredes que dejan pasar el sol
    std::vector<Bulb> bulbs_;
    std::vector<ScreenTri> tris_;
    std::vector<uint32_t> outline_;
    std::vector<std::vector<uint32_t>> bins_;
    Shade bvh_;
    std::vector<uint32_t> unit_;     // de cada pieza, el primer nodo de su conjunto
};
}  // namespace

double smoothNoise(double x, double y) {
    const double fx = std::floor(x), fy = std::floor(y);
    const int ix = int(fx), iy = int(fy);
    double u = x - fx, v = y - fy;
    u = u * u * (3 - 2 * u); v = v * v * (3 - 2 * v);
    const auto g = [](int a, int b) { return hash2(a, b) / 2147483647.5 - 1.0; };
    const double a = g(ix, iy) + (g(ix + 1, iy) - g(ix, iy)) * u;
    const double b = g(ix, iy + 1) + (g(ix + 1, iy + 1) - g(ix, iy + 1)) * u;
    return a + (b - a) * v;
}

std::pair<Color, Color> weatherSky(const Scene& s) {
    const Weather& w = s.weather;
    if (!w.any()) return {s.skyTop, s.skyBottom};
    const double c = overcast(w);
    const auto turn = [&](Color k, const double (&night)[3], double dim) {
        const double g = (k.r * 0.299 + k.g * 0.587 + k.b * 0.114) * (1 - dim * c * (1 - 0.6 * std::max(w.snow, w.fog)));
        const double grey[3] = {g * 0.96, g * 1.0, g * 1.05}, was[3] = {double(k.r), double(k.g), double(k.b)};
        uint8_t v[3];
        for (int i = 0; i < 3; ++i) { double q = was[i] + (grey[i] - was[i]) * c * 0.92; q += (night[i] - q) * w.night * 0.94; v[i] = uint8_t(std::clamp(q + 0.5, 0.0, 255.0)); }
        return Color{v[0], v[1], v[2]};
    };
    return {turn(s.skyTop, {12, 18, 42}, 0.32), turn(s.skyBottom, {40, 52, 86}, 0.24)};
}
Color dropTone(const Scene& s, const Style& st) {
    const Color low = weatherSky(s).second;
    double z[3] = {low.r / 255.0, low.g / 255.0, low.b / 255.0};
    for (double& v : z) v = 0.22 + 0.68 * v;
    if (!st.color) z[0] = z[1] = z[2] = z[0] * 0.299 + z[1] * 0.587 + z[2] * 0.114;
    return {uint8_t(z[0] * 255 + 0.5), uint8_t(z[1] * 255 + 0.5), uint8_t(z[2] * 255 + 0.5)};
}
static double viewScale(const Camera& c, int h) {
    return c.ortho ? h / c.orthoHeight : (h * 0.5) / (det::sin(c.fovY / 2) / det::cos(c.fovY / 2));
}
Vec3 projectPoint(const Camera& c, int w, int h, const Vec3& p) {
    const Vec3 v = c.pose.matrix().rigidInverse().point(p);
    const double s = viewScale(c, h) / (c.ortho ? 1.0 : std::max(-v.z, 1e-9));
    return {w * 0.5 + v.x * s, h * 0.5 - v.y * s, -v.z};
}
Hit pick(const Scene& s, const Camera& c, int w, int h, double x, double y) {
    const Mat4 cam = c.pose.matrix();
    const double k = 1.0 / viewScale(c, h), vx = (x - w * 0.5) * k, vy = (h * 0.5 - y) * k;
    const Vec3 o = cam.point(c.ortho ? Vec3{vx, vy, 0} : Vec3{}), d = cam.rotate(c.ortho ? Vec3{0, 0, -1} : Vec3{vx, vy, -1});
    const std::vector<Mat4> world = s.worldMatrices();
    std::unordered_map<Id, bool> shown{{0, true}};
    Hit hit;
    double best = 1e30;
    for (size_t i = 0; i < world.size(); ++i) {
        const Node& n = s.nodes()[i];
        if (!(shown[n.id] = n.visible && !n.locked && shown[n.parent] && !cutAway(n, world[i], c))) continue;
        const auto test = [&](const Vec3& a, const Vec3& b, const Vec3& f, Id id) {
            const Vec3 e1 = b - a, e2 = f - a, p = cross(d, e2);
            const double det = dot(e1, p);
            if (std::fabs(det) < 1e-14) return;
            const Vec3 r = o - a, q = cross(r, e1);
            const double u = dot(r, p) / det, v = dot(d, q) / det, z = dot(e2, q) / det;
            if (u < 0 || v < 0 || u + v > 1 || z < c.nearZ || z >= best) return;
            best = z;
            hit = {id, o + d * z};
        };
        if (n.skinned()) {
            const PosedSkin posed = poseSkin(s, i, world, 0);
            for (size_t t = 0; t < posed.skin->idx.size(); t += 3) {
                const Node& bone = s.nodes()[posed.nodeOf[posed.skin->owner[t / 3]]];
                if (bone.visible && !bone.locked) test(posed.pos[posed.skin->idx[t]], posed.pos[posed.skin->idx[t + 1]], posed.pos[posed.skin->idx[t + 2]], bone.id);
            }
        }
        if (n.shape.type == ShapeType::None) continue;
        const Mesh m = buildMesh(n.shape);
        for (size_t t = 0; t < m.idx.size(); t += 3) test(world[i].point(m.pos[m.idx[t]]), world[i].point(m.pos[m.idx[t + 1]]), world[i].point(m.pos[m.idx[t + 2]]), n.id);
    }
    return hit;
}

std::vector<char> pointsSeen(const Scene& s, const Camera& c, const std::vector<std::pair<Vec3, Id>>& points) {
    const std::vector<Mat4> world = s.worldMatrices();
    const auto& nodes = s.nodes();
    std::unordered_map<Id, uint32_t> root;       // a qué conjunto pertenece cada pieza
    std::unordered_map<Id, bool> shown{{0, true}};
    Bvh all;
    for (size_t i = 0; i < nodes.size(); ++i) {
        const Node& n = nodes[i];
        root[n.id] = n.parent && !n.skinned() && !n.jointed ? root[n.parent] : n.id;
        if (!(shown[n.id] = n.visible && shown[n.parent] && !cutAway(n, world[i], c))) continue;
        const auto put = [&](const Vec3& a, const Vec3& b, const Vec3& d) { all.tris.push_back({a, b - a, d - a, root[n.id], kNone - 1, 0}); };
        if (n.skinned()) {
            const PosedSkin k = poseSkin(s, i, world);
            for (size_t t = 0; t < k.skin->idx.size(); t += 3) put(k.pos[k.skin->idx[t]], k.pos[k.skin->idx[t + 1]], k.pos[k.skin->idx[t + 2]]);
        }
        if (n.shape.type == ShapeType::None || n.shape.type == ShapeType::Arc) continue;
        const Mesh m = buildMesh(n.shape);
        for (size_t t = 0; t < m.idx.size(); t += 3) put(world[i].point(m.pos[m.idx[t]]), world[i].point(m.pos[m.idx[t + 1]]), world[i].point(m.pos[m.idx[t + 2]]));
    }
    all.build();
    const Vec3 back = c.pose.rot.rotate({0, 0, 1});
    std::vector<char> out(points.size());
    for (size_t i = 0; i < points.size(); ++i) {
        const Vec3 d = c.ortho ? back * 1000 : c.pose.pos - points[i].first;
        const double l = length(d);
        out[i] = l < 1e-9 || !all.blocked(points[i].first, d * (1 / l), points[i].second, kNone, 1e-5, l);
    }
    return out;
}

Image render(const Scene& s, const Camera& c, const Style& st, const RenderSettings& rs) {
    if (rs.width < 1 || rs.height < 1 || rs.width > 20000 || rs.height > 20000 || rs.samples < 1 || rs.samples > 8 || rs.shadowTile < 1 || rs.shadowTile > 16 || rs.detail < 1 || rs.detail > 16 ||
        !(rs.dpi >= 10 && rs.dpi <= 2400) || rs.threads < 0)
        throw std::invalid_argument(tr("ajustes de render fuera de rango"));
    try { return Renderer(s, c, st, rs).run(); } catch (const Renderer::Stopped&) { return {}; }
}
}  // namespace art
