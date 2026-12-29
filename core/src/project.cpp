#include "artcore/i18n.hpp"
#include "artcore/project.hpp"
#include "artcore/body.hpp"
#include "artcore/building.hpp"
#include "artcore/creature.hpp"
#include <algorithm>
#include <set>
#include <functional>
#include <cmath>
#include <stdexcept>
namespace art {
namespace {
constexpr const char* kShapes[] = {"none", "box", "sphere", "cylinder", "capsule", "prism", "plane", "ball", "torus", "arc", "blade", "slab", "hip", "sculpt"};
constexpr const char* kRelief[] = {"picos", "colina", "meseta", "volcan", "sierra"};
[[noreturn]] void bad(const std::string& s) { throw std::runtime_error("proyecto: " + s); }

Json vec(const Vec3& v) { Json a = Json::array(); a.push(v.x); a.push(v.y); a.push(v.z); return a; }
Vec3 vec(const Json& j, Vec3 def = {}) {
    if (j.isNull()) return def;
    const auto& a = j.items();
    if (a.size() != 3) bad(tr("un vector necesita 3 números"));
    const Vec3 v{a[0].number(), a[1].number(), a[2].number()};
    if (std::fabs(v.x) > 1e6 || std::fabs(v.y) > 1e6 || std::fabs(v.z) > 1e6) bad(tr("coordenada fuera de rango"));
    return v;
}
Json color(Color c) {
    static const char* h = "0123456789abcdef";
    std::string s = "#";
    for (const uint8_t b : {c.r, c.g, c.b}) { s += h[b >> 4]; s += h[b & 15]; }
    return s;
}
Color color(const Json& j, Color def) {
    if (j.isNull()) return def;
    const std::string& s = j.string();
    uint8_t v[3] = {};
    if (s.size() != 7 || s[0] != '#') bad(tr("color no válido: ") + s);
    for (size_t i = 0; i < 6; ++i) {
        const char c = s[i + 1];
        const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (d < 0) bad(tr("color no válido: ") + s);
        v[i / 2] = uint8_t(v[i / 2] * 16 + d);
    }
    return {v[0], v[1], v[2]};
}
void putPose(Json& o, const Pose& p) {
    o.set("pos", vec(p.pos));
    Json q = Json::array();
    for (const double v : {p.rot.w, p.rot.x, p.rot.y, p.rot.z}) q.push(v);
    o.set("rot", std::move(q));
}
// "rot" = cuaternión [w,x,y,z]; "euler" = grados [x,y,z], cómodo a mano.
Pose getPose(const Json& j) {
    Pose p;
    p.pos = vec(j["pos"]);
    if (!j["rot"].isNull()) {
        const auto& a = j["rot"].items();
        if (a.size() != 4) bad(tr("un cuaternión necesita 4 números"));
        p.rot = {a[0].number(), a[1].number(), a[2].number(), a[3].number()};
        const double n = p.rot.norm2();
        if (!(n > 1e-6 && n < 1e6)) bad(tr("cuaternión no válido"));
        if (std::fabs(n - 1) > 1e-12) p.rot = p.rot.normalized();
    } else if (!j["euler"].isNull()) {
        const Vec3 e = vec(j["euler"]);
        p.rot = Quat::euler(rad(e.x), rad(e.y), rad(e.z));
    }
    return p;
}
Id getId(const Json& j) {
    const double d = j.isNull() ? 0 : j.number();
    if (!(d >= 0 && d < 4294967295.0) || d != std::floor(d)) bad(tr("identificador no válido"));
    return Id(d);
}
}  // namespace
Json sculptToJson(const Sculpt& s) {
    Json o = Json::object();
    o.set("cell", s.cell);
    if (s.rough > 0) { o.set("rough", s.rough); o.set("grain", s.grain); }
    if (s.seed) o.set("seed", s.seed);
    if (s.land.x > 0) { o.set("land", vec(s.land)); o.set("relief", kRelief[std::clamp(s.relief, 0, 4)]); }
    static constexpr const char *kinds[] = {"ellipsoid", "cone", "box", "profile"}, *steps[] = {"add", "cut", "over"};
    for (int step = 0; step < 3; ++step) {
        Json list = Json::array();
        bool any = false;
        for (const SculptPart& p : s.parts) {
            if (p.step != step) continue;
            Json k = Json::object();
            if (p.kind) k.set("shape", kinds[p.kind]);
            k.set("pos", vec(p.pos));
            if (p.kind == 1) k.set("to", vec(p.to));
            if (p.euler.x != 0 || p.euler.y != 0 || p.euler.z != 0) k.set("euler", vec(p.euler));
            if (p.path) { Json l = Json::array(); for (const Vec3& v : *p.path) { l.push(v.y); l.push(v.z); } k.set("path", std::move(l)); }
            k.set("dims", vec(p.dims));
            k.set("soft", p.soft);
            if (p.round > 0) k.set("round", p.round);
            if (p.both) k.set("both", true);
            list.push(std::move(k));
            any = true;
        }
        if (any) o.set(steps[step], std::move(list));
    }
    return o;
}
Sculpt sculptFromJson(const Json& j) {
    Sculpt s;
    s.cell = j.number("cell", 0.05);
    s.rough = j.number("rough", 0);
    s.grain = j.number("grain", 1);
    s.seed = int(j.number("seed", 0));
    s.land = vec(j["land"], {});
    if (!(s.cell >= 0.0001 && s.cell <= 100 && s.rough >= 0 && s.rough < 100 && s.grain > 0 && s.grain < 1e4 && std::abs(s.seed) < 100000)) bad(tr("escultura no válida"));
    if (s.land.x > 0 || s.land.y > 0) {
        if (!(s.land.x > 0 && s.land.y > 0 && s.land.z > 0 && s.land.x < 1e4 && s.land.y < 1e4 && s.land.z < 1e4)) bad(tr("terreno no válido"));
        const std::string r = j.string("relief", "picos");
        const auto it = std::find(std::begin(kRelief), std::end(kRelief), r);
        if (it == std::end(kRelief)) bad(tr("relieve desconocido: ") + r);
        s.relief = int(it - std::begin(kRelief));
    }
    int step = 0;
    for (const char* name : {"add", "cut", "over"}) {
        if (const Json& list = j[name]; !list.isNull())
            for (const Json& p : list.items()) {
                SculptPart k;
                const std::string t = p.string("shape", "ellipsoid");
                k.kind = t == "cone" ? 1 : t == "box" ? 2 : t == "profile" ? 3 : 0;
                if (!k.kind && t != "ellipsoid") bad(tr("pieza de escultura desconocida: ") + t);
                k.step = uint8_t(step);
                k.both = p.boolean("both", false);
                k.pos = vec(p["pos"]); k.to = vec(p["to"], k.pos); k.euler = vec(p["euler"], {}); k.dims = vec(p["dims"]);
                k.soft = std::clamp(p.number("soft", 0.05), 1e-4, 100.0);
                k.round = std::clamp(p.number("round", 0), 0.0, 1.0);
                if (k.kind == 3) {
                    const auto& v = p["path"].items();
                    if (v.size() < 6 || v.size() % 2 || v.size() > 400) bad(tr("perfil no válido"));
                    std::vector<Vec3> line;
                    for (size_t i = 0; i < v.size(); i += 2) { line.push_back({0, v[i].number(), v[i + 1].number()}); if (!(length(line.back()) < 1e4)) bad(tr("perfil no válido")); }
                    k.path = std::make_shared<const std::vector<Vec3>>(std::move(line));
                    k.dims.y = k.dims.z = 1;
                    k.round = std::clamp(p.number("round", 0), 0.0, std::min(k.dims.x, 100.0));
                }
                if (!(k.dims.x > 0 && (k.kind == 1 ? k.dims.y >= 0 : k.dims.y > 0 && k.dims.z > 0) && std::max({k.dims.x, k.dims.y, k.dims.z, length(k.pos), length(k.to)}) < 1e4)) bad(tr("medida no válida en una escultura"));
                s.parts.push_back(k);
            }
        ++step;
    }
    if (s.parts.size() > 2000 || (s.parts.empty() && !(s.land.x > 0))) bad(tr("escultura vacía o con demasiadas piezas"));
    s.key = sculptToJson(s).dump();
    return s;
}
namespace {
Json putNode(const Node& n) {
    Json o = Json::object();
    o.set("id", n.id);
    if (n.parent) o.set("parent", n.parent);
    o.set("name", n.name);
    if (n.made) {                    // el edificio la vuelve a calcular
        o.set("made", true);
        if (!n.visible) o.set("visible", false);
        return o;
    }
    putPose(o, n.local);
    if (n.shape.type != ShapeType::None) {
        o.set("shape", kShapes[int(n.shape.type)]);
        o.set("dims", vec(n.shape.dims));
        o.set("segments", n.shape.segments);
        if (n.shape.outline) {
            Json cs = Json::array();
            for (const auto& c : *n.shape.outline) { Json k = Json::array(); for (const Flat& p : c) { k.push(p.x); k.push(p.z); } cs.push(std::move(k)); }
            o.set("outline", std::move(cs));
        }
        if (n.shape.sculpt) o.set("sculpt", sculptToJson(*n.shape.sculpt));
        o.set("color", color(n.color));
    }
    if (!n.visible) o.set("visible", false);
    if (!n.castShadow) o.set("castShadow", false);
    if (n.locked) o.set("locked", true);
    if (n.jointed) o.set("jointed", true);
    if (!n.rig.empty()) o.set("rig", n.rig);
    if (n.unit && n.parent) o.set("unit", true);
    if (n.size != 1) o.set("size", n.size);
    if (n.joinOutline) o.set("joinOutline", true);
    if (!n.pattern.empty()) { o.set("pattern", n.pattern); o.set("patternSize", n.patternSize); o.set("color2", color(n.second)); }
    if (!n.inked) o.set("inked", false);
    if (n.shine > 0) o.set("shine", n.shine);
    if (n.lamp) {
        Json k = Json::object();
        k.set("power", n.lamp->power); k.set("reach", n.lamp->reach);
        if (n.lamp->cone > 0) { k.set("cone", n.lamp->cone); k.set("dir", vec(n.lamp->dir)); }
        k.set("color", color(n.lamp->color));
        o.set("lamp", std::move(k));
    }
    if (!n.person.empty()) o.set("person", n.person);
    if (n.building) o.set("building", n.building->toJson());
    if (n.creature) o.set("creature", n.creature->toJson());
    if (n.body) o.set("body", n.body->toJson());
    if (n.face) o.set("face", faceToJson(*n.face));
    return o;
}
Node getNode(const Json& j) {
    Node n;
    n.id = getId(j["id"]);
    n.parent = getId(j["parent"]);
    n.name = j.string("name", "");
    n.made = j.boolean("made", false);
    n.local = getPose(j);
    const std::string t = j.string("shape", "none");
    const auto it = std::find(std::begin(kShapes), std::end(kShapes), t);
    if (it == std::end(kShapes)) bad(tr("forma desconocida: ") + t);
    n.shape.type = ShapeType(it - std::begin(kShapes));
    n.shape.dims = vec(j["dims"], n.shape.dims);
    const Vec3 d = n.shape.dims;
    const bool cyl = n.shape.type == ShapeType::Cylinder, flat = n.shape.type == ShapeType::Plane;
    if (n.shape.type != ShapeType::None &&
        (n.shape.type == ShapeType::Ball ? !(d.x > 0 && d.y >= 0 && d.y <= 0.8 && d.z >= 0 && d.z <= 1) :
         (cyl ? !(d.x >= 0 && d.y >= 0 && d.x + d.y > 0) : !(d.x > 0 && d.y > 0)) || (!flat && n.shape.type != ShapeType::Torus && !(d.z > 0))))
        bad(tr("dimensiones no válidas en \"") + n.name + "\"");
    const double seg = j.number("segments", 32);
    if (!(seg >= 3 && seg <= 256)) bad(tr("número de segmentos no válido"));
    n.shape.segments = int(seg);
    if (n.shape.type == ShapeType::Sculpt) n.shape.sculpt = std::make_shared<const Sculpt>(sculptFromJson(j["sculpt"]));
    if (n.shape.type == ShapeType::Slab) {
        Contours cs;
        size_t total = 0;
        for (const Json& c : j["outline"].items()) {
            const auto& v = c.items();
            if (v.size() < 6 || v.size() % 2 || (total += v.size()) > 20000) bad(tr("contorno no válido en \"") + n.name + "\"");
            cs.emplace_back();
            for (size_t i = 0; i < v.size(); i += 2) {
                cs.back().push_back({v[i].number(), v[i + 1].number()});
                if (!(std::fabs(cs.back().back().x) < 1e5 && std::fabs(cs.back().back().z) < 1e5)) bad(tr("contorno no válido"));
            }
        }
        n.shape.outline = std::make_shared<const Contours>(std::move(cs));
    }
    n.color = color(j["color"], n.color);
    n.visible = j.boolean("visible", true);
    n.castShadow = j.boolean("castShadow", true);
    n.locked = j.boolean("locked", false);
    n.jointed = j.boolean("jointed", false);
    n.rig = j.string("rig", "");
    n.unit = j.boolean("unit", false);
    n.size = j.number("size", 1);
    if (!(n.size > 1e-4 && n.size < 1e4)) bad(tr("tamaño no válido en \"") + n.name + "\"");
    n.joinOutline = j.boolean("joinOutline", false);
    n.pattern = j.string("pattern", "");
    n.patternSize = j.number("patternSize", 1);
    n.shine = j.number("shine", 0);
    if (const Json& k = j["lamp"]; !k.isNull()) {
        Lamp l;
        l.power = std::clamp(k.number("power", 1), 0.0, 100.0); l.reach = std::clamp(k.number("reach", 8), 0.05, 200.0);
        l.cone = std::clamp(k.number("cone", 0), 0.0, 180.0); l.dir = vec(k["dir"], l.dir); l.color = color(k["color"], l.color);
        if (!(length(l.dir) > 1e-9)) bad(tr("dirección de luz no válida"));
        n.lamp = std::make_shared<const Lamp>(l);
    }
    n.second = color(j["color2"], n.second);
    n.inked = j.boolean("inked", true);
    n.person = j.string("person", "");
    if (!(n.patternSize > 0.001 && n.patternSize < 1e4 && n.shine >= 0 && n.shine <= 1)) bad(tr("superficie no válida en \"") + n.name + "\"");
    if (!j["building"].isNull()) n.building = std::make_shared<const Building>(Building::fromJson(j["building"]));
    if (!j["creature"].isNull()) n.creature = std::make_shared<const Creature>(Creature::fromJson(j["creature"]));
    if (!j["body"].isNull()) n.body = std::make_shared<const Body>(Body::fromJson(j["body"]));
    if (!j["face"].isNull()) n.face = std::make_shared<const Face>(faceFromJson(j["face"]));
    return n;
}
void getView(const Json& j, Scene& s) {
    if (!j["cameras"].isNull())
        for (const Json& c : j["cameras"].items()) s.cameras.push_back(cameraFromJson(c));
    if (!j["lights"].isNull())
        for (const Json& l : j["lights"].items()) {
            Light k;
            k.name = l.string("name", "");
            k.toLight = vec(l["toLight"], k.toLight);
            k.intensity = l.number("intensity", 1);
            k.shadows = l.boolean("shadows", true);
            if (!(length(k.toLight) > 1e-9 && k.intensity >= 0 && k.intensity <= 100)) bad(tr("luz no válida"));
            s.lights.push_back(k);
        }
    s.name = j.string("name", "");
    s.skyTop = color(j["skyTop"], s.skyTop);
    s.skyBottom = color(j["skyBottom"], s.skyBottom);
    s.lamps = j.boolean("lamps", false);
    s.loose = std::clamp(j.number("loose", Scene::kLoose), 0.0, 1.0);
    if (const Json& w = j["weather"]; !w.isNull()) {
        const auto get = [&](const char* k, double lo, double hi) { return std::clamp(w.number(k, 0), lo, hi); };
        s.weather = {get("rain", 0, 1), get("snow", 0, 1), get("fog", 0, 1), get("cloud", 0, 1), get("wind", -1, 1), get("night", 0, 1)};
    }
}
}  // namespace

Json colorToJson(Color c) { return color(c); }
Color colorFromJson(const Json& j, Color def) { return color(j, def); }
Json cameraToJson(const Camera& c) {
    Json k = Json::object();
    k.set("name", c.name);
    putPose(k, c.pose);
    k.set("fovY", c.fovY);
    k.set("near", c.nearZ);
    k.set("ortho", c.ortho);
    k.set("orthoHeight", c.orthoHeight);
    return k;
}
Camera cameraFromJson(const Json& c) {
    Camera k;
    k.name = c.string("name", "");
    k.pose = c["eye"].isNull() ? getPose(c) : Camera::lookAt(vec(c["eye"]), vec(c["target"]));
    k.fovY = c["fovDeg"].isNull() ? c.number("fovY", k.fovY) : rad(c["fovDeg"].number());
    k.nearZ = c.number("near", k.nearZ);
    k.ortho = c.boolean("ortho", false);
    k.orthoHeight = c.number("orthoHeight", k.orthoHeight);
    if (!(k.fovY > 0.01 && k.fovY < 3.0 && k.nearZ > 1e-4 && k.nearZ < 1e4 && k.orthoHeight > 1e-3 && k.orthoHeight < 1e6))
        bad(tr("cámara no válida"));
    return k;
}
// Grupos sin forma, con piezas visibles, que no son huesos ni conjuntos aparte (la rueda de un coche).
static std::vector<Id> looseGroups(const Scene& s) {
    std::unordered_map<Id, std::set<std::string>> bones;
    std::set<Id> parents, taken;
    std::vector<Id> out;
    for (const Node& n : s.nodes()) {
        if (n.shape.type != ShapeType::None) parents.insert(n.parent);
        if (n.body) for (const Node& b : bodySkeleton(*n.body)) bones[n.id].insert(b.name);
        if (n.creature) for (const Creature::Bone& b : n.creature->bones) bones[n.id].insert(b.name);
    }
    for (const Node& n : s.nodes()) {
        if (!n.parent || n.shape.type != ShapeType::None || n.made || !parents.count(n.id) || s.unitOf(n.id) == n.id) continue;
        Id top = n.parent;                                   // el conjunto, contando los grupos ya encontrados
        while (!taken.count(top) && s.unitOf(top) != top) top = s.find(top)->parent;
        const Node& owner = *s.find(top);
        if (!taken.count(top) && owner.skinned() ? !bones[owner.id].count(n.name) : !owner.jointed) { out.push_back(n.id); taken.insert(n.id); }
    }
    return out;
}
Json creatureAsset(const Scene& s, Id root, const std::string& title) {
    const Node& r = *s.find(root);
    Json o = Json::object(), ps = Json::array();
    o.set("name", title); o.set("kind", "animal"); o.set("group", "Mis animales"); o.set("rig", r.rig); o.set("creature", r.creature->toJson());
    if (r.size != 1) o.set("size", r.size);
    for (const Node& n : s.nodes()) {
        if (n.shape.type == ShapeType::None || s.unitOf(n.id) != root) continue;
        const Node* p = s.find(n.parent);
        for (const Creature::Bone& b : r.creature->bones) {
            if (!p || b.name != p->name) continue;
            Node k = n;
            k.parent = 0; k.unit = false;
            const double grow = r.size * (ofHead(*r.creature, b.name) ? r.creature->head : 1);
            scaleShape(k, 1 / grow);
            k.local.pos = k.local.pos * (1 / grow);
            k.local = Pose::fromMatrix(boneRest(b) * k.local.matrix());
            Json q = putNode(k);
            q.set("bone", b.name);
            ps.push(std::move(q));
        }
    }
    o.set("pieces", std::move(ps));
    return o;
}
Json sceneToJson(const Scene& s) {
    Json o = Json::object(), nodes = Json::array(), cams = Json::array(), lights = Json::array();
    for (const Node& n : s.nodes()) nodes.push(putNode(n));
    for (const Camera& c : s.cameras) cams.push(cameraToJson(c));
    for (const Light& l : s.lights) {
        Json k = Json::object();
        k.set("name", l.name);
        k.set("toLight", vec(l.toLight));
        k.set("intensity", l.intensity);
        k.set("shadows", l.shadows);
        lights.push(std::move(k));
    }
    o.set("name", s.name);
    o.set("skyTop", color(s.skyTop));
    o.set("skyBottom", color(s.skyBottom));
    if (s.lamps) o.set("lamps", true);
    if (s.loose != Scene::kLoose) o.set("loose", s.loose);
    if (const Weather& w = s.weather; w.any()) {       // solo si hay algo: los cómics anteriores no cambian
        Json k = Json::object();
        for (const auto& [name, v] : {std::pair{"rain", w.rain}, std::pair{"snow", w.snow}, std::pair{"fog", w.fog}, std::pair{"cloud", w.cloud}, std::pair{"wind", w.wind}, std::pair{"night", w.night}}) if (v != 0) k.set(name, v);
        o.set("weather", std::move(k));
    }
    if (!looseGroups(s).empty()) o.set("groups", true);       // son piezas: al leer no se separan
    o.set("cameras", std::move(cams));
    o.set("lights", std::move(lights));
    o.set("nodes", std::move(nodes));
    return o;
}
Scene sceneFromJson(const Json& j) {
    Scene s;
    getView(j, s);
    for (const Json& n : j["nodes"].items()) s.insert(getNode(n));
    // Archivos anteriores a "unit": lo que lleva un personaje, y lo unido a ello,
    // se reconoce porque es un grupo sin forma que no es ningún hueso.
    if (!j.boolean("groups", false)) for (const Id id : looseGroups(s)) s.find(id)->unit = true;
    std::vector<std::pair<Id, std::shared_ptr<const Building>>> built;
    for (const Node& n : s.nodes()) if (n.building) built.push_back({n.id, n.building});
    for (const auto& [id, b] : built) setBuilding(s, id, *b);
    return s;
}
// Da a cada cuerpo las imágenes que nombran sus marcas. Si falta alguna, esa marca no se dibuja.
static std::shared_ptr<const Body> withImages(const Body& b, std::map<std::string, std::shared_ptr<const Asset>>& known, const std::function<std::string(const std::string&)>& read) {
    Body c = b;
    for (const Json& m : c.marks) {
        const std::string name = m.string("image", "");
        if (name.empty() || c.images.count(name)) continue;
        auto& a = known[name];
        if (!a) {
            const std::string bytes = read(name);
            if (bytes.empty()) continue;
            a = std::make_shared<const Asset>(Asset{bytes, decodeImage(bytes)});
        }
        c.images[name] = a;
    }
    return std::make_shared<const Body>(std::move(c));
}
static void attachImages(Project& p, std::map<std::string, std::shared_ptr<const Asset>>& known, const std::function<std::string(const std::string&)>& read) {
    for (Scene& s : p.scenes) {
        std::vector<Id> all;
        for (const Node& n : s.nodes()) if (n.body && !n.body->marks.empty()) all.push_back(n.id);
        for (const Id id : all) s.find(id)->body = withImages(*s.find(id)->body, known, read);
    }
}
void saveProject(const Project& p, const fs::path& file, const std::vector<ZipEntry>& extras) {
    Json o = Json::object(), scenes = Json::array();
    o.set("format", "comic-project");
    o.set("version", Project::kVersion);
    o.set("title", p.title);
    o.set("author", p.author);
    for (const Scene& s : p.scenes) scenes.push(sceneToJson(s));
    o.set("scenes", std::move(scenes));
    std::vector<ZipEntry> all{{"project.json", o.dump()}};
    all.insert(all.end(), extras.begin(), extras.end());
    // Las imágenes de los tatuajes viajan con las escenas.
    for (const Scene& s : p.scenes)
        for (const Node& n : s.nodes()) {
            if (!n.body) continue;
            for (const Json& m : n.body->marks) {
                const auto i = n.body->images.find(m.string("image", ""));
                if (i == n.body->images.end() || std::any_of(all.begin(), all.end(), [&](const ZipEntry& e) { return e.name == i->first; })) continue;
                all.push_back({i->first, i->second->bytes});
            }
        }
    writeFile(file, zipWrite(all));
}
Project loadProject(const fs::path& file, std::vector<ZipEntry>* extras) {
    std::vector<ZipEntry> all = zipRead(readFile(file));
    for (const ZipEntry& e : all) {
        if (e.name != "project.json") continue;
        const Json j = Json::parse(e.data);
        if (j.string("format", "") != "comic-project") bad(tr("formato desconocido"));
        if (j.number("version", 0) > Project::kVersion) bad(tr("creado con una versión más nueva del programa"));
        Project p;
        p.title = j.string("title", "");
        p.author = j.string("author", "");
        for (const Json& s : j["scenes"].items()) p.scenes.push_back(sceneFromJson(s));
        std::map<std::string, std::shared_ptr<const Asset>> images;
        attachImages(p, images, [&](const std::string& name) -> std::string {
            for (const ZipEntry& z : all) if (z.name == name) return z.data;
            return {};
        });
        if (extras) *extras = std::move(all);
        return p;
    }
    bad(tr("falta project.json"));
}

std::vector<std::string> Library::list(const std::string& category) const {
    std::vector<std::string> out;
    for (const fs::path& r : {root_, user_}) {
        std::error_code ec;
        if (r.empty()) continue;
        for (const auto& e : fs::directory_iterator(r / category, ec))
            if (e.path().extension() == ".json") out.push_back(category + "/" + pathToUtf8(e.path().stem()));
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}
bool Library::mine(const std::string& ref) const {
    std::error_code ec;
    return !user_.empty() && fs::is_regular_file(user_ / pathFromUtf8(ref + ".json"), ec);
}
Json Library::load(const std::string& ref) const {
    // Una referencia nunca puede salir de la carpeta de la biblioteca.
    if (ref.empty() || ref.find("..") != std::string::npos || ref.find('\\') != std::string::npos ||
        ref.find(':') != std::string::npos || ref[0] == '/')
        bad(tr("referencia de biblioteca no válida: ") + ref);
    try {
        // Lo del usuario manda sobre lo incluido si se llama igual.
        std::error_code ec;
        const fs::path mine = user_ / pathFromUtf8(ref + ".json");
        return Json::parse(readFile(!user_.empty() && fs::exists(mine, ec) ? mine : root_ / pathFromUtf8(ref + ".json"), size_t(64) << 20));
    } catch (const std::exception& e) {
        throw std::runtime_error("biblioteca, " + ref + ": " + e.what());
    }
}
// La ropa se nombra por su archivo; aquí se incrusta para que el proyecto no
// dependa de la biblioteca. {"use": "clothes/x", ...} cambia lo que indique.
Json Library::resolveWear(const Json& w) const {
    if (w.type() == Json::Type::String) return load(w.string());
    if (w["use"].isNull()) return w;
    Json o = load(w["use"].string());
    for (const auto& [k, v] : w.members()) if (k != "use") o.replace(k, v);
    return o;
}
Json Library::resolveBody(const Json& body) const {
    Json out = body;
    for (const char* list : {"wear", "marks"}) {
        if (body[list].isNull()) continue;
        Json all = Json::array();
        for (const Json& w : body[list].items()) all.push(resolveWear(w));
        out.replace(list, std::move(all));
    }
    return out;
}
Body Library::makeBody(const Json& body, const Body* base) const {
    Body b = Body::fromJson(resolveBody(body));
    if (base) b.images = base->images;
    std::map<std::string, std::shared_ptr<const Asset>> known;
    return *withImages(b, known, [&](const std::string& name) -> std::string {
        if (name.rfind("images/", 0) != 0 || name.find("..") != std::string::npos || name.find('\\') != std::string::npos || name.find(':') != std::string::npos) bad(tr("nombre de imagen no válido: ") + name);
        for (const fs::path& r : {user_, root_}) {
            std::error_code ec;
            if (!r.empty() && fs::exists(r / pathFromUtf8(name), ec)) return readFile(r / pathFromUtf8(name), size_t(200) << 20);
        }
        return {};
    });
}
Id Library::instantiate(Scene& s, const std::string& ref, const std::string& name, const Pose& at, Id parent, int depth) const {
    const Json j = load(ref);
    Scene tmp;
    Node root;
    root.name = name.empty() ? j.string("name", ref) : name;
    root.local = at;
    root.unit = true;
    const std::string kind = j.string("kind", "object");
    root.rig = j.string("rig", "");
    if (!j["body"].isNull()) root.person = name.empty() ? ref : ref + "/" + name;
    root.jointed = kind == "character" || kind == "animal";
    const Id r = tmp.add(root);
    if (!j["body"].isNull()) {  // personaje descrito por sus medidas
        setBody(tmp, r, makeBody(j["body"]));
        tmp.find(r)->face = std::make_shared<const Face>();
    }
    if (!j["creature"].isNull()) {   // animal: su esqueleto sale de su descripción
        const auto c = std::make_shared<const Creature>(Creature::fromJson(j["creature"]));
        tmp.find(r)->creature = c;
        std::vector<Id> made{r};
        for (Node n : creatureSkeleton(*c)) { n.parent = made.at(n.parent); made.push_back(tmp.add(std::move(n))); }
        // Piezas rígidas (ojos, pico): cuelgan de un hueso por su nombre, en el sistema del animal en reposo.
        if (!j["pieces"].isNull())
            for (const Json& p : j["pieces"].items()) {
                Node n = getNode(p);
                const Id bone = tmp.findByName(p["bone"].string(), r);
                if (!bone) bad(tr("hueso inexistente: ") + p["bone"].string());
                n.id = 0;
                n.parent = bone;
                for (const Creature::Bone& b : c->bones) if (b.name == tmp.find(bone)->name) n.local = Pose::fromMatrix(boneRest(b).rigidInverse() * n.local.matrix());
                if (c->head != 1 && ofHead(*c, tmp.find(bone)->name)) { n.local.pos = n.local.pos * c->head; scaleShape(n, c->head); }
                tmp.add(std::move(n));
            }
        if (!j["size"].isNull()) tmp.resize(r, j["size"].number());        // una cría
    }
    if (!j["building"].isNull()) setBuilding(tmp, r, Building::fromJson(j["building"]));
    // Lo que ya trae puesto: los muebles de una habitación. Son elementos aparte, unidos a ella.
    if (!j["instances"].isNull())
        for (const Json& i : j["instances"].items()) {
            if (i["asset"].string() == ref || depth > 3) bad(tr("elemento dentro de sí mismo: ") + ref);
            place(tmp, i, r, depth + 1);
        }
    // Habitación guardada por el usuario: sus muebles tal como estaban, y de qué pieza cuelga cada uno.
    if (!j["contents"].isNull()) {
        if (depth > 3) bad(tr("demasiados niveles en ") + ref);
        const Scene in = sceneFromJson(j["contents"]);
        size_t k = 0;
        for (const Node& n : std::vector<Node>(in.nodes())) {
            if (n.parent) continue;
            const Json* h = k < j["hangs"].items().size() ? &j["hangs"].items()[k] : nullptr;
            ++k;
            const Id piece = h && !h->string().empty() ? tmp.findByName(h->string(), r) : r;
            const Id made = tmp.copySubtree(in, n.id, piece ? piece : r);
            tmp.find(made)->unit = true;
        }
    }
    tmp.reorder();                                       // el mismo orden que tendrá al abrir el archivo
    if (j["nodes"].isNull()) return s.copySubtree(tmp, r, parent);
    std::unordered_map<Id, Id> ids{{0, r}};
    for (const Json& nj : j["nodes"].items()) {
        Node n = getNode(nj);
        const Id old = n.id;
        const auto p = ids.find(n.parent);
        if (!old || ids.count(old) || p == ids.end()) bad(tr("jerarquía no válida en ") + ref);
        n.parent = p->second;
        ids[old] = tmp.add(std::move(n));
    }
    return s.copySubtree(tmp, r, parent);
}
std::vector<Id> furnitureOf(const Scene& s, Id room) {
    std::vector<Id> out;
    const Node* r = s.find(room);
    Vec3 lo, hi;
    if (!r || !s.bounds(room, lo, hi, true)) return out;
    for (const Node& n : s.nodes()) {
        if (n.id == room || n.skinned() || s.isAncestor(n.id, room)) continue;
        if (n.parent) { if (n.unit && s.unitOf(n.parent) == room) out.push_back(n.id); continue; }
        // Lo que está suelto cuenta si queda dentro.
        Vec3 a, b;
        if (n.locked || n.building || !s.bounds(n.id, a, b)) continue;
        const Vec3 m = (a + b) * 0.5;
        if (m.x > lo.x && m.x < hi.x && m.y > lo.y && m.y < hi.y && m.z > lo.z - 0.05 && m.z < hi.z) out.push_back(n.id);
    }
    return out;
}
Json furnishedToJson(const Scene& s, Id room, const std::string& name, const std::string& group) {
    const Node* r = s.find(room);
    if (!r || !r->building) bad(tr("elige una habitación"));
    Json o = Json::object(), hangs = Json::array();
    Scene in;
    const Mat4 back = s.worldMatrix(room).rigidInverse();
    for (const Id id : furnitureOf(s, room)) {
        const Node* n = s.find(id);
        const Id made = in.copySubtree(s, id, 0);
        in.find(made)->unit = true;
        if (!n->parent) in.find(made)->local = Pose::fromMatrix(back * n->local.matrix());
        // Lo que llevan encima personas o animales se queda fuera.
        std::unordered_set<Id> people;
        for (const Node& q : in.nodes()) if (q.skinned()) people.insert(q.id);
        in.prune(people);
        hangs.push(n->parent && n->parent != room ? s.find(n->parent)->name : std::string());
    }
    o.set("name", name); o.set("kind", "object"); o.set("group", group);
    o.set("building", r->building->toJson());
    if (!in.nodes().empty()) { o.set("contents", sceneToJson(in)); o.set("hangs", std::move(hangs)); }
    return o;
}
RigBook Library::loadRigs() const {
    RigBook b;
    for (const std::string& r : list("rigs")) b[r.substr(5)] = Rig::fromJson(load(r));
    return b;
}
// Coloca un elemento de una receta con todos sus cambios. holder: de quién cuelga si no dice otra cosa.
Id Library::place(Scene& s, const Json& i, Id holder, int depth) const {
    // "parent": "Perro/hocico" cuelga el elemento de una pieza ya colocada.
    Id parent = holder;
    if (!i["parent"].isNull()) {
        const std::string& path = i["parent"].string();
        for (size_t a = 0; a <= path.size();) {
            const size_t b = std::min(path.find('/', a), path.size());
            if (!(parent = s.findByName(path.substr(a, b - a), parent))) bad(tr("no existe ") + path);
            a = b + 1;
        }
    }
    const Id root = instantiate(s, i["asset"].string(), i.string("name", ""), getPose(i), parent, depth);
    // Medidas de alguna pieza: "dims": {"balon": [0.1, 0.5, 0]}.
    if (!i["dims"].isNull())
        for (const auto& [piece, d] : i["dims"].members()) {
            Node* n = s.find(s.findByName(piece, root));
            if (!n) bad(tr("pieza inexistente: ") + piece);
            Json j = putNode(*n);
            j.replace("dims", d);
            n->shape = getNode(j).shape;
        }
    if (const Json& k = i["building"]; !k.isNull()) {
        const std::shared_ptr<const Building> base = s.find(root)->building;
        if (!base) bad(tr("este elemento no es un edificio: ") + i["asset"].string());
        Json change = k;
        if (k["kind"].isNull() && !base->kind.empty()) change.set("kind", base->kind);
        const Building over = Building::fromJson(change);
        if (over.kind != base->kind) bad(tr("no se puede cambiar la clase de ") + i["asset"].string());
        Building b = *base;
        for (const auto& [n, v] : over.params) b.params[n] = v;
        for (const auto& [n, v] : over.colors) b.colors[n] = v;
        for (const auto& [n, v] : over.patterns) b.patterns[n] = v;
        for (const auto& [n, v] : over.open) b.open[n] = v;
        if (!k["sign"].isNull()) b.sign = over.sign;
        setBuilding(s, root, b);
    }
    if (const Json& k = i["creature"]; !k.isNull()) {     // colores y dibujo del pelaje
        Node* n = s.find(root);
        if (!n->creature) bad(tr("este elemento no es un animal con pelaje: ") + i["asset"].string());
        Creature c = *n->creature;
        if (!k["colors"].isNull()) for (const auto& [key, v] : k["colors"].members()) c.colors[key] = color(v, {});
        c.coat = int(std::clamp(k.number("coat", c.coat), 0.0, double(coatNames().size() - 1)));
        c.coatAmount = std::clamp(k.number("coatAmount", c.coatAmount), 0.0, 1.0);
        c.coatSize = std::clamp(k.number("coatSize", c.coatSize), 0.2, 5.0);
        c.head = std::clamp(k.number("head", c.head), 0.5, 2.5);
        setCreature(s, root, c);
    }
    if (!i["size"].isNull()) s.resize(root, i["size"].number());
    // Cambios sobre el personaje de la biblioteca: medidas, colores o ropa.
    if (const Json& k = i["body"]; !k.isNull()) {
        const std::shared_ptr<const Body> base = s.find(root)->body;
        if (!base) bad(tr("este elemento no tiene cuerpo editable: ") + i["asset"].string());
        Json m = base->toJson();
        for (const char* part : {"params", "colors"})
            if (!k[part].isNull()) {
                Json o = m[part];
                for (const auto& [n, v] : k[part].members()) o.replace(n, v);
                m.replace(part, std::move(o));
            }
        for (const char* part : {"wear", "missing", "marks"}) if (!k[part].isNull()) m.replace(part, k[part]);
        setBody(s, root, makeBody(m, base.get()));
    }
    if (!i["pose"].isNull() || !i["face"].isNull() || !i["hand_izq"].isNull() || !i["hand_der"].isNull()) {
        const RigBook rigs = loadRigs();
        const Rig* rig = rigOf(s, root, rigs);
        if (!rig) bad(tr("este elemento no admite poses: ") + i["asset"].string());
        if (!i["pose"].isNull()) applyPose(s, root, *rig, load("poses/" + i["pose"].string()));
        for (const char* e : {"izq", "der"})
            if (const Json& h = i[std::string("hand_") + e]; !h.isNull()) applyHand(s, root, *rig, load("hands/" + h.string()), e);
        if (!i["face"].isNull()) applyExpression(s, root, *rig, load("expressions/" + i["face"].string()));
    }
    if (!i["gesture"].isNull()) {
        const RigBook rigs = loadRigs();
        const Rig* rig = rigOf(s, root, rigs);
        if (!rig) bad(tr("este elemento no admite gestos: ") + i["asset"].string());
        applyGesture(s, root, *rig, load("gestures/" + i["gesture"].string()));
    }
    // Giros adicionales de articulaciones, en grados, sobre la pose base.
    if (!i["joints"].isNull()) for (const Json& q : i["joints"].items()) {
        const std::string& joint = q["joint"].string();
        Node* n = s.find(s.findByName(joint, root));
        if (!n) bad(tr("articulación inexistente: ") + joint);
        const Vec3 e = vec(q["euler"]);
        n->local.rot = (n->local.rot * Quat::euler(rad(e.x), rad(e.y), rad(e.z))).normalized();
    }
    if (!i["paint"].isNull())                           // color de alguna pieza: "paint": {"chapa": "#a02020"}
        for (const auto& [piece, c] : i["paint"].members()) {
            Node* n = s.find(s.findByName(piece, root));
            if (!n) bad(tr("pieza inexistente: ") + piece);
            n->color = color(c, n->color);
        }
    if (!i["hide"].isNull())                            // piezas que no se ven: "hide": ["cristales"]
        for (const Json& piece : i["hide"].items()) {
            Node* n = s.find(s.findByName(piece.string(), root));
            if (!n) bad(tr("pieza inexistente: ") + piece.string());
            n->visible = false;
        }
    if (Node* n = s.find(root); !i["scale"].isNull() && n) bad(tr("los elementos no tienen escala: usa sus medidas"));
    return root;
}
Scene Library::buildScene(const Json& recipe) const {
    Scene s;
    getView(recipe, s);
    for (const Json& i : recipe["instances"].items()) place(s, i, 0);
    // Manos y pies que alcanzan un punto o una pieza ("Hacha/agarre"), al final:
    // así pueden buscar elementos colocados después.
    const auto locate = [&](const std::string& path) {
        Id at = 0;
        for (size_t a = 0; a <= path.size();) {
            const size_t b = std::min(path.find('/', a), path.size());
            if (!(at = s.findByName(path.substr(a, b - a), at))) bad(tr("no existe ") + path);
            a = b + 1;
        }
        return at;
    };
    if (!recipe["reach"].isNull()) {
        const RigBook rigs = loadRigs();
        for (const Json& r : recipe["reach"].items()) {
            const Id who = locate(r["who"].string());
            const Rig* rig = rigOf(s, who, rigs);
            const Chain* c = rig ? rig->chainOf(r["end"].string()) : nullptr;
            if (!c) bad(tr("esa pieza no puede alcanzar nada: ") + r["end"].string());
            Vec3 to = vec(r["at"]);
            if (!r["node"].isNull()) to = s.worldMatrix(locate(r["node"].string())).point(to);
            reach(s, who, *rig, *c, to, r.boolean("limits", true));
        }
    }
    return s;
}
}  // namespace art
