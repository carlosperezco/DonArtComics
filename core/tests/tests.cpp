// Pruebas del núcleo, sin bibliotecas externas.
#include <algorithm>
#include <clocale>
#include <cstdio>
#include <functional>
#include <map>
#include "artcore/building.hpp"
#include "artcore/plan.hpp"
#include "artcore/project.hpp"
#include "artcore/render.hpp"
using namespace art;
static int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; std::printf("FALLO linea %d: %s\n", __LINE__, #c); } } while (0)
static bool same(const Vec3& a, const Vec3& b, double e = 1e-12) { return length(a - b) < e; }
static bool throws(const std::function<void()>& f) { try { f(); } catch (const std::exception&) { return true; } return false; }

static void trig() {
    double worst = 0;
    for (int i = -40000; i <= 40000; ++i) {
        const double x = i * 0.001;
        worst = std::max({worst, std::fabs(det::sin(x) - std::sin(x)), std::fabs(det::cos(x) - std::cos(x))});
        const double y = det::sin(x * 3), z = det::cos(x);
        worst = std::max(worst, std::fabs(det::atan2(y, z) - std::atan2(y, z)));
    }
    CHECK(worst < 2e-15);
}
static void transforms() {
    const Pose p{Quat::euler(0.3, -1.1, 2.0), {1, 2, 3}};
    const Mat4 m = p.matrix(), i = m * m.rigidInverse();
    CHECK(same(i.point({4, 5, 6}), {4, 5, 6}));
    CHECK(same(m.point({4, 5, 6}), p.rot.rotate({4, 5, 6}) + p.pos));
    CHECK(same(Pose::fromMatrix(m).matrix().point({4, 5, 6}), m.point({4, 5, 6})));
    // R = Rz Ry Rx: X -> (Rx) X -> (Ry 90) -Z -> (Rz) -Z
    CHECK(same(Quat::euler(0.7, kPi / 2, 0.4).rotate({1, 0, 0}), {0, 0, -1}));
}
static void hierarchy() {
    Scene s;
    const auto bone = [&](const char* n, Id par, Vec3 at) { Node k; k.name = n; k.parent = par; k.local.pos = at; return s.add(k); };
    const Id body = bone("cuerpo", 0, {10, 0, 1}), arm = bone("brazo", body, {0, 0, 1}), fore = bone("antebrazo", arm, {1, 0, 0}),
             hand = bone("mano", fore, {1, 0, 0}), finger = bone("dedo", hand, {0.5, 0, 0});
    CHECK(same(s.worldMatrix(finger).translation(), {12.5, 0, 2}));
    s.find(arm)->local.rot = Quat::axisAngle({0, 0, 1}, kPi / 2);
    CHECK(same(s.worldMatrix(finger).translation(), {10, 2.5, 2}));
    s.find(fore)->local.rot = Quat::axisAngle({0, 0, 1}, -kPi / 2);
    CHECK(same(s.worldMatrix(finger).translation(), {11.5, 1, 2}));
    CHECK(same(s.worldMatrices().back().translation(), {11.5, 1, 2}));
    {   // girar una articulación en ejes globales arrastra a la mano y no mueve el hombro
        const Vec3 shoulder = s.worldMatrix(arm).translation(), h = s.worldMatrix(hand).translation();
        const Quat before = s.find(arm)->local.rot;
        s.find(body)->local.rot = Quat::euler(0.4, 0.2, 1);
        const Vec3 h1 = s.worldMatrix(hand).translation(), o = s.worldMatrix(arm).translation();
        const Vec3 ax = normalized({1, 2, -1});
        s.rotateWorld(arm, ax, 0.7);
        CHECK(same(s.worldMatrix(arm).translation(), o));
        CHECK(same(s.worldMatrix(hand).translation(), o + Quat::axisAngle(ax, 0.7).rotate(h1 - o)));
        s.find(body)->local.rot = {};
        s.find(arm)->local.rot = before;
        CHECK(same(s.worldMatrix(arm).translation(), shoulder) && same(s.worldMatrix(hand).translation(), h));
    }
    CHECK(throws([&] { s.reparent(arm, finger); }));
    CHECK(throws([&] { s.reparent(arm, 999); }));
    const Id other = bone("otro", 0, {-3, 4, 0});
    s.reparent(hand, other);
    CHECK(same(s.worldMatrix(finger).translation(), {11.5, 1, 2}));
    s.reparent(body, other);  // el padre se creó después que el hijo
    bool ordered = true;
    std::map<Id, bool> seen;
    for (const Node& n : s.nodes()) { ordered &= !n.parent || seen.count(n.parent); seen[n.id] = true; }
    CHECK(ordered && s.nodes().size() == 6);
    const Id copy = s.copySubtree(s, body, 0);
    CHECK(s.nodes().size() == 9 && copy != body);
    s.find(copy)->local.pos.x += 5;
    CHECK(!same(s.worldMatrix(copy).translation(), s.worldMatrix(body).translation()));
    s.remove(other);
    CHECK(s.nodes().size() == 3 && s.find(copy) && !s.find(finger));
}
static void camera() {
    Camera c;
    const Vec3 t{1, 2, 3};
    c.pose = Camera::lookAt({5, -4, 6}, t);
    const double d = length(c.pose.pos - t);
    for (int i = 0; i < 50; ++i) c.orbit(t, 0.1, 0.02);
    CHECK(std::fabs(length(c.pose.pos - t) - d) < 1e-9);
    CHECK(same(normalized(t - c.pose.pos), c.pose.rot.rotate({0, 0, -1}), 1e-9));
    CHECK(same(Camera::lookAt({0, 0, 9}, {}).rot.rotate({0, 0, -1}), {0, 0, -1}));
}
static void meshes() {
    for (const ShapeType t : {ShapeType::Box, ShapeType::Sphere, ShapeType::Cylinder, ShapeType::Capsule, ShapeType::Prism, ShapeType::Hip}) {
        const Mesh m = buildMesh({t, {0.8, 0.5, 1.2}, 24});
        Vec3 mid;
        for (const Vec3& p : m.pos) mid = mid + p * (1.0 / double(m.pos.size()));
        bool out = true;
        for (size_t i = 0; i < m.idx.size(); i += 3) {
            const Vec3 a = m.pos[m.idx[i]], n = cross(m.pos[m.idx[i + 1]] - a, m.pos[m.idx[i + 2]] - a);
            out &= dot(n, a - mid) > 0 && dot(n, m.nrm[m.idx[i]] + m.nrm[m.idx[i + 1]] + m.nrm[m.idx[i + 2]]) > 0;
        }
        CHECK(out && !m.idx.empty());
    }
}
static void json() {
    const char* t = "{\"a\": [1, -2.5e3, true, null], \"b\": {\"c\": \"\\u00f1 \\ud83d\\ude00 \\\"x\\\"\\n\"}}";
    const Json j = Json::parse(t);
    CHECK(j["a"].items()[1].number() == -2500);
    CHECK(j["b"]["c"].string() == "\xc3\xb1 \xf0\x9f\x98\x80 \"x\"\n");
    CHECK(Json::parse(j.dump()).dump() == j.dump());
    CHECK(Json::parse(Json(0.1 + 0.2).dump()).number() == 0.1 + 0.2);
    for (const char* b : {"", "{", "[1,]", "{\"a\":1,}", "[1] 2", "\"abc", "nul", "1e999", "\"\\ud800\"", "+1"})
        CHECK(throws([&] { Json::parse(b); }));
    CHECK(throws([] { Json::parse(std::string(100000, '[')); }));
}
static void zip() {
    const std::vector<ZipEntry> in{{"a.txt", std::string(5000, 'x')}, {"d/\xc3\xb1.bin", std::string("\0\1\2", 3)}, {"vacio", ""}};
    for (const bool c : {true, false}) {
        const std::string z = zipWrite(in, c);
        const auto out = zipRead(z);
        CHECK(out.size() == 3 && out[0].data == in[0].data && out[1].name == in[1].name && out[1].data == in[1].data && out[2].data.empty());
        int silent = 0;
        for (size_t n = 0; n < z.size(); ++n) silent += !throws([&] { zipRead(std::string_view(z).substr(0, n)); });
        CHECK(silent == 0);
        for (size_t n = 0; n < z.size(); ++n) {  // ningún byte alterado puede tumbar el programa
            std::string q = z;
            q[n] = char(q[n] ^ 0x5a);
            throws([&] { zipRead(q, 1 << 20); });
        }
        CHECK(throws([&] { zipRead(z, 100); }));
    }
}
static void projectAndRender() {
    const fs::path root = pathFromUtf8(ART_ROOT);
    const Library lib(root / "library");
    Project p;
    p.title = "Jard\xc3\xadn";
    const Json recipe = Json::parse(readFile(root / "examples" / "jardin.json"));
    for (const Json& s : recipe["scenes"].items()) p.scenes.push_back(lib.buildScene(s));
    const fs::path file = fs::temp_directory_path() / pathFromUtf8("artcore_prueba_\xc3\xb1.zip");
    saveProject(p, file);
    const std::string bytes = readFile(file);
    Project q = loadProject(file);
    saveProject(q, file);
    CHECK(readFile(file) == bytes);
    CHECK(q.title == p.title && q.scenes[0].nodes().size() == p.scenes[0].nodes().size());
    fs::remove(file);
    CHECK(throws([&] { lib.load("../examples/jardin"); }));
    CHECK(throws([&] { lib.load("objects/no-existe"); }));

    // Huellas de referencia. Si cambian sin querer, el render dejó de ser reproducible.
    const std::map<std::string, uint64_t> golden = {
#include "golden.inc"
    };
    RenderSettings rs;
    rs.width = 330; rs.height = 217; rs.dpi = 72;
    for (const std::string& name : lib.list("styles")) {
        const Style st = Style::fromJson(lib.load(name));
        uint64_t all = 0;
        for (size_t c = 0; c < q.scenes[0].cameras.size(); ++c) {
            rs.threads = 1;
            const uint64_t a = render(p.scenes[0], p.scenes[0].cameras[c], st, rs).hash();
            rs.threads = 7;
            CHECK(render(q.scenes[0], q.scenes[0].cameras[c], st, rs).hash() == a);
            all = all * 31 + a;
        }
        const auto g = golden.find(name);
        if (g == golden.end() || g->second != all) std::printf("  {\"%s\", 0x%016llxull},\n", name.c_str(), static_cast<unsigned long long>(all));
        CHECK(g != golden.end() && g->second == all);
    }
    // Soltura del fondo: se guarda solo si se cambia y, en 0, el dibujo es el de antes de que existiera.
    CHECK(sceneToJson(p.scenes[0]).dump().find("loose") == std::string::npos);
    Scene tight = p.scenes[0];
    tight.loose = 0;
    CHECK(sceneFromJson(sceneToJson(tight)).loose == 0);
    const std::map<std::string, uint64_t> before = {{"styles/boligrafo", 0x6727b551bb455e50ull}, {"styles/tinta-color", 0x2928c9af04a571b6ull}, {"styles/linea-clara", 0x1364ef7c669a01b4ull}};
    rs.threads = 0;
    for (const char* name : {"styles/boligrafo", "styles/tinta-color", "styles/linea-clara"}) {
        const Style st = Style::fromJson(lib.load(name));
        uint64_t all = 0;
        for (const Camera& c : tight.cameras) all = all * 31 + render(tight, c, st, rs).hash();
        const auto g = before.find(name);
        CHECK(g != before.end() && g->second == all);
    }
    // Cámara dentro de un objeto y muy cerca del suelo: recorte sin fallos.
    Camera c;
    c.pose = Camera::lookAt({0, 0, 1}, {3, -9, 0.2});
    CHECK(render(p.scenes[0], c, Style{}, rs).rgb.size() == size_t(330 * 217 * 3));
    rs.width = 0;
    CHECK(throws([&] { render(p.scenes[0], c, Style{}, rs); }));
}
void terrain() {
    const auto item = [](LandItem::Kind k, std::vector<Point2> p, bool curved = false) { LandItem i; i.kind = k; i.points = std::move(p); i.curved = curved; i.name = "x"; if (k == LandItem::Kind::Road) i.material = "asfalto"; return i; };
    using K = LandItem::Kind;
    const auto area = [](const Node& n) { double a = 0; for (const auto& c : *n.shape.outline) { std::vector<Point2> r; for (const Flat& f : c) r.push_back({f.x, f.z}); a += landArea(r); } return a; };
    const auto named = [](const std::vector<Node>& v, const char* s) -> const Node* { for (const Node& n : v) if (n.name == s) return &n; return nullptr; };
    // Contornos que se cruzan y curvas que pasan por sus puntos
    CHECK(crossesItself({{0, 0}, {4, 4}, {4, 0}, {0, 4}}) && !crossesItself({{0, 0}, {4, 0}, {4, 4}, {0, 4}}));
    const LandItem blob = item(K::Zone, {{0, 0}, {6, 1}, {7, 6}, {1, 5}}, true);
    const auto line = landLine(blob);
    for (const Point2& p : blob.points) CHECK(std::any_of(line.begin(), line.end(), [&](const Point2& q) { return std::fabs(p.x - q.x) + std::fabs(p.y - q.y) < 1e-6; }));
    CHECK(!crossesItself(line) && line.size() > 16);
    // El mar queda a la izquierda de la línea y llega al horizonte
    const auto sea = landOutline(item(K::Beyond, {{-10, 5}, {10, 5}}));
    CHECK(!crossesItself(sea) && landArea(sea) > 3e6);
    CHECK(std::all_of(sea.begin(), sea.end(), [](const Point2& p) { return p.y > 4.99; }));
    // Calle recta de 40 x 7 m con aceras de 2: áreas exactas
    Terrain t;
    LandItem road = item(K::Road, {{-20, 0}, {20, 0}});
    t.items = {road};
    auto n = terrainNodes(t);
    CHECK(n.size() == 5 && n[0].name == "suelo" && n[0].shape.type == ShapeType::Plane);
    CHECK(std::fabs(area(*named(n, "x")) - 40.1 * 7.2) < 1.5 && std::fabs(area(*named(n, "acera")) - 40 * 2 * 1.84) < 1.5);
    CHECK(named(n, "raya")->shape.outline->size() == 10);
    // Un cruce en T: una sola calzada, dos aceras sin tapar la bocacalle, y sin rayas dentro
    LandItem side = item(K::Road, {{0, 0}, {0, 20}});
    t.items = {road, side};
    n = terrainNodes(t);
    CHECK(named(n, "Asfalto")->shape.outline->size() == 1 && named(n, "acera")->shape.outline->size() == 3);
    for (const auto& c : *named(n, "raya")->shape.outline) for (const Flat& f : c) CHECK(!(std::fabs(f.x) < 3.5 && f.z > 0.2 && f.z < 4.5));
    // Una rotonda deja su hueco
    LandItem ring = item(K::Road, {{12, 0}, {0, 12}, {-12, 0}, {0, -12}, {12, 0.01}}, true);
    ring.lines = false;
    t.items = {ring};
    n = terrainNodes(t);
    CHECK(named(n, "x")->shape.outline->size() == 2);
    const double hole = landArea([&] { std::vector<Point2> r; for (const Flat& f : (*named(n, "x")->shape.outline)[1]) r.push_back({f.x, f.z}); return r; }());
    CHECK(hole * landArea([&] { std::vector<Point2> r; for (const Flat& f : (*named(n, "x")->shape.outline)[0]) r.push_back({f.x, f.z}); return r; }()) < 0);
    // Guardado, y nada raro al leer
    LandItem z = blob; z.edge = 1.5; z.tinted = true; z.color = {1, 2, 3}; z.material = "rio";
    LandItem cross = item(K::Crossing, {{3, 0}});
    t.items = {z, item(K::Beyond, {{-10, 5}, {10, 5}}), road, cross};
    t.base = "arena";
    const Terrain back = Terrain::fromJson(Json::parse(t.toJson().dump()));
    CHECK(back.toJson().dump() == t.toJson().dump() && back.items.size() == 4 && back.items[0].edge == 1.5 && back.items[0].color.g == 2);
    for (const char* bad : {R"({"base":"queso"})", R"({"items":[{"kind":"zona","points":[0,0,1,1]}]})", R"({"items":[{"kind":"tubo","points":[0,0,1,1,2,0]}]})", R"({"items":[{"kind":"calle","points":[0,0,1,1],"width":900}]})", R"({"items":[{"kind":"zona","points":[0,0,1,1,1e9,0]}]})", R"({"items":[{"kind":"zona","points":[0,0,1,1,3]}]})"})
        CHECK(throws([&] { Terrain::fromJson(Json::parse(bad)); }));
    // En la escena: un edificio más, bloqueado, que conserva sus piezas al cambiar y se dibuja igual con cualquier número de hilos
    Scene s;
    Node r;
    r.name = "Terreno";
    const Id id = s.add(std::move(r));
    Building b;
    b.kind = "terreno";
    b.land = std::make_shared<const Terrain>(t);
    setBuilding(s, id, b);
    CHECK(s.find(id)->locked && s.nodes().size() == terrainNodes(t).size() + 1);
    const Id floor = s.findByName("suelo");
    setBuilding(s, id, Building::fromJson(Json::parse(s.find(id)->building->toJson().dump())));
    CHECK(s.findByName("suelo") == floor);
    Camera c;
    c.pose = Camera::lookAt({4, -12, 1.7}, {0, 3, 0.5});
    RenderSettings rs;
    rs.width = 200; rs.height = 140; rs.threads = 1;
    const Image one = render(s, c, Style{}, rs);
    rs.threads = 5;
    CHECK(render(s, c, Style{}, rs).hash() == one.hash());
    CHECK(pick(s, c, 200, 140, 100, 120).node == 0);         // un clic en el suelo no elige nada
    // En el plano, cada zona con su forma, y nunca como un edificio
    const Plan p = planOf(s);
    CHECK(p.groups.size() == 1 && p.groups[0].kind == PlanGroup::Kind::Ground);
    for (const PlanPiece& q : p.pieces) if (q.rings.size() == 1 && q.rings[0].size() == line.size()) CHECK(std::fabs(landArea(q.rings[0]) - landArea(line)) < 1e-6);
    CHECK(std::any_of(p.pieces.begin(), p.pieces.end(), [&](const PlanPiece& q) { return q.rings.size() == 1 && q.rings[0].size() == line.size(); }));
}
int main() {
    // GTK activa el idioma del sistema; la coma decimal no debe afectar a nada.
    for (const char* l : {"it_IT.UTF-8", "es_ES.UTF-8", "de_DE.UTF-8", "Italian_Italy.1252"}) if (std::setlocale(LC_ALL, l)) break;
    try { trig(); transforms(); hierarchy(); camera(); meshes(); json(); zip(); terrain(); projectAndRender(); }
    catch (const std::exception& e) { std::printf("excepcion: %s\n", e.what()); return 1; }
    std::printf("%d comprobaciones, %d fallos\n", checks, failures);
    return failures != 0;
}
