#include "artcore/i18n.hpp"
// Pruebas del modelo de cómic.
#include <algorithm>
#include <array>
#include <set>
#include "rescue.hpp"
#include "artcore/creature.hpp"
#include "artcore/building.hpp"
#include "artcore/plan.hpp"
#include "artcore/seat.hpp"
#include <cmath>
#include <cstdio>
#include "landedit.hpp"
#include "placement.hpp"
#include "wardrobe.hpp"
extern "C" {
#include <jpeglib.h>
}
using namespace comic;
static int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; std::printf("FALLO linea %d: %s\n", __LINE__, #c); } } while (0)
template <class F> static bool throws(F f) { try { f(); } catch (const std::exception&) { return true; } return false; }
static bool eq(double a, double b) { return std::fabs(a - b) < 1e-9; }
// JPEG de prueba: izquierda roja, derecha azul, con orientación EXIF opcional.
static std::string testJpeg(int w, int h, int orientation) {
    jpeg_compress_struct c;
    jpeg_error_mgr e;
    c.err = jpeg_std_error(&e);
    jpeg_create_compress(&c);
    unsigned char* mem = nullptr;
    unsigned long n = 0;
    jpeg_mem_dest(&c, &mem, &n);
    c.image_width = JDIMENSION(w); c.image_height = JDIMENSION(h);
    c.input_components = 3; c.in_color_space = JCS_RGB;
    jpeg_set_defaults(&c);
    jpeg_set_quality(&c, 95, TRUE);
    jpeg_start_compress(&c, TRUE);
    if (orientation) {
        const unsigned char x[] = {'E', 'x', 'i', 'f', 0, 0, 'I', 'I', 42, 0, 8, 0, 0, 0, 1, 0, 0x12, 1, 3, 0, 1, 0, 0, 0, (unsigned char)orientation, 0, 0, 0, 0, 0, 0, 0};
        jpeg_write_marker(&c, JPEG_APP0 + 1, x, sizeof x);
    }
    std::vector<unsigned char> row(size_t(w) * 3);
    for (int x = 0; x < w; ++x) { row[size_t(x) * 3] = x < w / 2 ? 255 : 0; row[size_t(x) * 3 + 2] = x < w / 2 ? 0 : 255; }
    JSAMPROW r = row.data();
    for (int y = 0; y < h; ++y) jpeg_write_scanlines(&c, &r, 1);
    jpeg_finish_compress(&c);
    std::string out(reinterpret_cast<char*>(mem), n);
    jpeg_destroy_compress(&c);
    free(mem);
    return out;
}
int main() try {
    const art::fs::path root = art::pathFromUtf8(ART_ROOT);
    const art::Library lib(root / "library");
    const Resources styles = loadResources(root / "library");
    for (const PageFormat& f : formatPresets()) CHECK(f.valid());

    Comic c = Comic::create({});
    CHECK(c.pages.size() == 3 && c.pages[0].role == Role::Cover && c.pages[2].role == Role::Back && c.pages[1].panels.size() == 3);
    const auto g = c.grid(3, 2, {{0, 0, 1, 2}});
    CHECK(g.size() == 5 && eq(g[0].w, c.format.width - 2 * c.format.margin));
    CHECK(eq(g[4].x + g[4].w, c.format.width - c.format.margin) && eq(g[4].y + g[4].h, c.format.height - c.format.margin));
    CHECK(throws([&] { c.grid(2, 2, {{0, 0, 1, 2}, {0, 1, 2, 1}}); }));
    CHECK(throws([&] { c.grid(2, 2, {{1, 1, 2, 1}}); }));
    CHECK(c.applyGrid(1, g) == 0 && c.pages[1].panels.size() == 5);
    CHECK(c.applyGrid(1, c.grid(1, 2)) == 3 && c.pages[1].panels.size() == 2);
    c.mergePanels(1, 0, 1);
    CHECK(c.pages[1].panels.size() == 1 && eq(c.pages[1].panels[0].box().w, c.format.width - 2 * c.format.margin));

    // Escena enlazada frente a copia
    CHECK(c.project.scenes.empty() && c.pages[0].panels[0].blank() && c.pages[1].panels[0].blank());
    c.newScene(1, 0);
    c.pages[1].panels[0].camera.fovY = 0.5;
    const size_t linked = c.addPanel(1, Panel::oval({20, 20, 40, 30})), copy = c.addPanel(1, Panel::triangle({70, 20, 40, 30}));
    auto& ps = c.pages[1].panels;
    CHECK(ps[linked].blank() && ps[copy].blank());
    c.useScene(1, linked, 0);
    c.copyScene(1, copy, 0);
    CHECK(ps[linked].camera.fovY == 0.5 && ps[copy].camera.fovY == 0.5 && c.project.scenes[1].name != c.project.scenes[0].name);
    {   // página nueva en blanco; las escenas sin usar se conservan hasta pedir que se quiten
        Comic k = c;
        const size_t at = k.addPage(2, 2);
        CHECK(k.pages[at].panels.size() == 4 && k.pages[at].panels[3].blank());
        k.clearScene(1, copy);
        const art::fs::path f = art::fs::temp_directory_path() / "comic_blanco.zip";
        save(k, f);
        Comic r = load(f);
        art::fs::remove(f);
        CHECK(r.project.scenes.size() == 2 && r.pages[1].panels[copy].blank() && !r.pages[1].panels[linked].blank());
        CHECK(r.dropUnusedScenes() == 1 && r.project.scenes.size() == 1 && r.pages[1].panels[copy].blank());
        ComposeOptions o;
        o.dpi = 20;
        CHECK(!composePage(r, at, styles, o).rgb.empty());
    }
    {   // casa y luego personajes: nadie queda dentro de otro
        Comic k = Comic::create({});
        k.newScene(1, 0);
        art::Scene& s = k.project.scenes[0];
        std::vector<art::Id> ids;
        for (const char* ref : {"objects/cesped", "characters/maniqui-nino", "objects/casa", "characters/perro", "characters/maniqui-adulto"})
            ids.push_back(placeAsset(lib, s, ref, k.pages[1].panels[0]));
        bool apart = true;
        for (size_t i = 1; i < ids.size(); ++i)
            for (size_t j = i + 1; j < ids.size(); ++j) {
                art::Vec3 a, b, u, v;
                apart &= s.bounds(ids[i], a, b) && s.bounds(ids[j], u, v) && (a.x > v.x || u.x > b.x || a.y > v.y || u.y > b.y);
            }
        CHECK(apart);
    }
    CHECK(ps[linked].scene == ps[0].scene && ps[copy].scene != ps[0].scene);
    art::Node n; n.name = "x";
    c.project.scenes[ps[0].scene].add(n);
    CHECK(c.project.scenes[ps[linked].scene].nodes().size() == 1 && c.project.scenes[ps[copy].scene].nodes().empty());
    CHECK(ps[linked].contains({40, 35}) && !ps[linked].contains({21, 21}) && ps[copy].contains({90, 40}) && !ps[copy].contains({72, 22}));

    // Cambiar el formato conserva sangrado y márgenes
    PageFormat a4 = formatPresets()[1];
    c.setFormat(a4);
    const Rect cover = c.pages[0].panels[0].box(), first = ps[0].box();
    CHECK(eq(cover.x, -a4.bleed) && eq(cover.w, a4.width + 2 * a4.bleed) && eq(first.x, a4.margin) && eq(first.w, a4.width - 2 * a4.margin));
    a4.margin = 200;
    CHECK(throws([&] { c.setFormat(a4); }) && c.format.margin == 12);
    CHECK(throws([&] { c.removePage(0); }));

    History h;
    h.push(c);
    c.addPage(2, 2);
    CHECK(c.pages.size() == 4 && h.undo(c) && c.pages.size() == 3 && h.redo(c) && c.pages.size() == 4 && !h.redo(c));
    CHECK(h.undo(c) && !h.canUndo());

    const art::fs::path tmp = art::fs::temp_directory_path() / art::pathFromUtf8("comic_prueba_\xc3\xb1.zip");
    const Comic d = fromRecipe(lib, art::Json::parse(art::readFile(root / "examples" / "jardin.json")), *styles.fonts);
    save(d, tmp);
    const std::string bytes = art::readFile(tmp);
    const Comic e = load(tmp);
    save(e, tmp);
    CHECK(art::readFile(tmp) == bytes);
    CHECK(art::loadProject(tmp).scenes.size() == d.project.scenes.size());  // lo que abrirá la app de animación
    ComposeOptions o;
    o.dpi = 40; o.samples = 2; o.threads = 1;
    const art::Image one = composePage(d, 1, styles, o);
    o.threads = 5;
    CHECK(composePage(e, 1, styles, o).hash() == one.hash());
    const uint64_t ref = 0x2501d15670cf850aull;
    if (one.hash() != ref) std::printf("huella de pagina: 0x%016llxull\n", static_cast<unsigned long long>(one.hash()));
    CHECK(one.hash() == ref);
    CHECK(exportPdf(e, styles, tmp, 30, true) && art::readFile(tmp).rfind("%PDF-1.7", 0) == 0);
    CHECK(exportCbz(e, styles, tmp, 30) && art::zipRead(art::readFile(tmp)).size() == e.pages.size() + 1);
    CHECK(throws([&] { load(tmp); }));
    art::fs::remove(tmp);

    // Naturaleza y tiempo
    {
        const auto whole = [](const art::Building& b) {        // mallas con caras, sin valores raros y con normales de longitud 1
            const auto made = art::buildingNodes(b);
            bool good = !made.empty();
            for (const art::Node& n : made) {
                const art::Mesh m = art::buildMesh(n.shape);
                good &= m.idx.size() >= 12 && m.pos.size() == m.nrm.size();
                for (size_t i = 0; i < m.pos.size(); ++i) good &= std::isfinite(m.pos[i].x + m.pos[i].y + m.pos[i].z) && std::fabs(art::length(m.nrm[i]) - 1) < 1e-6;
            }
            return good;
        };
        for (const char* ref : {"objects/arbol-frondoso", "objects/arbol-pino", "objects/arbol-seco", "objects/arbusto-flores", "objects/montana-nevada", "objects/roca-grupo"}) {
            const art::Json source = lib.load(ref);
            const art::Building b = art::Building::fromJson(source["building"]);
            CHECK(whole(b));
            CHECK(art::Building::fromJson(art::Json::parse(b.toJson().dump())).toJson().dump() == b.toJson().dump());
            for (const art::BuildingParam& q : art::buildingParams(b.kind.c_str()))
                for (const double v : {q.lo, q.hi}) {
                    art::Building x = b;
                    x.params[q.key] = v;
                    const bool good = whole(x);
                    if (!good) std::printf("  %s con %s = %g\n", ref, q.key, v);
                    CHECK(good);
                }
            art::Building other = b;                             // otra variación, otra forma; la misma, idéntica
            other.params["variacion"] = b.get("variacion") + 1;
            CHECK(art::buildMesh(art::buildingNodes(other)[0].shape).pos.size() != art::buildMesh(art::buildingNodes(b)[0].shape).pos.size() || art::buildingNodes(other)[0].shape.sculpt->key != art::buildingNodes(b)[0].shape.sculpt->key);
            CHECK(art::buildingNodes(b)[0].shape.sculpt->key == art::buildingNodes(b)[0].shape.sculpt->key);
        }
        CHECK(throws([] { art::Building::fromJson(art::Json::parse(R"({"kind": "arbol", "params": {"pisos": 2}})")); }) && throws([] { art::Building::fromJson(art::Json::parse(R"({"kind": "nube"})")); }));
        for (const std::string& ref : lib.list("objects")) {     // todo lo esculpido se guarda y se lee igual
            art::Scene z;
            lib.instantiate(z, ref, "", {});
            const std::string a = art::sceneToJson(z).dump();
            const art::Scene back = art::sceneFromJson(art::Json::parse(a));
            const std::string b = art::sceneToJson(back).dump();
            if (b != a) { size_t k = 0; while (a[k] == b[k]) ++k; std::printf("  %s: %.70s | %.70s\n", ref.c_str(), a.substr(k > 40 ? k - 40 : 0).c_str(), b.substr(k > 40 ? k - 40 : 0).c_str()); }
            CHECK(b == a);
        }
        const art::Json recipe = art::Json::parse(R"({"title": "t", "pages": [], "scenes": [{"weather": {"rain": 0.7, "wind": 0.3, "night": 0.2}, "lights": [{"toLight": [0.4, -0.8, 0.7]}],
            "instances": [{"asset": "objects/calle-asfalto", "name": "Calle"}, {"asset": "characters/ladron", "name": "Gato", "pos": [1, 0, 0], "pose": "caminar-paraguas", "hand_der": "agarre"},
                {"asset": "objects/paraguas", "name": "P", "hold": "Gato", "paint": {"tela": "#102030"}}, {"asset": "objects/coche", "name": "Coche", "pos": [-2, 1, 0], "hide": ["cristales"]}, {"asset": "objects/arbol-pino", "name": "Pino", "pos": [3, 6, 0]}],
            "cameras": [{"eye": [1, -7, 1.6], "target": [0, 0, 1], "fovDeg": 40}]}]})");
        const Comic rain = fromRecipe(lib, recipe, *styles.fonts);
        const art::Scene& w = rain.project.scenes[0];
        const art::Id gato = w.findByName("Gato"), umbrella = w.findByName("P");
        CHECK(w.unitOf(w.find(umbrella)->parent) == gato && w.find(w.findPart("tela", umbrella))->color.g == 32);
        CHECK(!w.find(w.findPart("cristales", w.findByName("Coche")))->visible);
        const art::Scene same = art::sceneFromJson(art::Json::parse(art::sceneToJson(w).dump()));
        CHECK(same.weather.rain == 0.7 && same.weather.wind == 0.3 && same.weather.night == 0.2 && same.weather.snow == 0);
        art::Scene dry = w;
        dry.weather = {};
        CHECK(art::sceneToJson(dry).dump().find("weather") == std::string::npos);
        CHECK(art::weatherSky(dry).first.b == dry.skyTop.b && art::weatherSky(w).first.b != w.skyTop.b);
        for (const char* st : {"realista", "linea-clara", "manga", "tinta", "noir", "boceto"}) {
            art::RenderSettings rs;
            rs.width = 220; rs.height = 160; rs.samples = 1; rs.threads = 1;
            const uint64_t one = art::render(w, w.cameras[0], styles.styles.at(st), rs).hash();
            rs.threads = 5;
            CHECK(art::render(same, w.cameras[0], styles.styles.at(st), rs).hash() == one);
            CHECK(art::render(dry, w.cameras[0], styles.styles.at(st), rs).hash() != one);
            for (const art::Weather& k : {art::Weather{0, 0.8, 0, 0, 0.2, 0}, art::Weather{0, 0, 1, 0, 0, 0}, art::Weather{1, 1, 1, 1, -1, 1}}) {
                art::Scene other = w;
                other.weather = k;
                CHECK(art::render(other, w.cameras[0], styles.styles.at(st), rs).rgb.size() == size_t(220 * 160 * 3));
            }
        }
    }

    // Habitaciones: piezas sanas con cualquier ajuste, muebles puestos y paredes que se quitan de en medio
    {
        const art::Library house(root / "library");
        int rooms = 0, furnished = 0;
        for (const std::string& ref : house.list("objects")) {
            const art::Json j = house.load(ref);
            if (j["building"].isNull() || j["building"].string("kind", "") != "habitacion") continue;
            ++rooms;
            const art::Building b = art::Building::fromJson(j["building"]);
            CHECK(art::Building::fromJson(art::Json::parse(b.toJson().dump())).toJson().dump() == b.toJson().dump());
            art::Scene s;
            const art::Id r = house.instantiate(s, ref, "Cuarto", {{}, {3, 2, 0}});
            size_t things = 0;
            for (const art::Node& n : s.nodes()) things += n.unit && n.parent && s.isAncestor(r, n.id);
            CHECK(things == (j["instances"].isNull() ? 0 : j["instances"].items().size()));
            furnished += things > 0;
            const std::string saved = art::sceneToJson(s).dump();          // ida y vuelta con sus muebles
            CHECK(art::sceneToJson(art::sceneFromJson(art::Json::parse(saved))).dump() == saved);
            const art::Vec3 before = s.nodes().back().local.pos;
            art::Building wide = b;                                        // cambiar las medidas no toca los muebles
            wide.params["ancho"] = b.get("ancho") + 1;
            art::setBuilding(s, r, wide);
            size_t after = 0;
            for (const art::Node& n : s.nodes()) after += n.unit && n.parent && s.isAncestor(r, n.id);
            CHECK(after == things && (things == 0 || art::length(s.nodes().back().local.pos - before) < 1e-12));
        }
        CHECK(rooms >= 14 && furnished >= 9);
        art::Building room = art::Building::fromJson(art::Json::parse(R"({"kind": "habitacion", "params": {"ventanas_frente": 1, "ventanas_derecha": 2, "puertas_fondo": 1}})"));
        for (const art::BuildingParam& q : art::buildingParams("habitacion"))
            for (const double v : {q.lo, q.hi}) {
                art::Building x = room;
                x.params[q.key] = v;
                bool sound = true;
                for (const art::Node& n : art::buildingNodes(x)) {
                    if (n.shape.type == art::ShapeType::None) continue;
                    const art::Mesh m = art::buildMesh(n.shape);
                    sound &= !m.idx.empty();
                    for (const art::Vec3& p : m.pos) sound &= std::isfinite(p.x + p.y + p.z);
                }
                if (!sound) std::printf("  habitación: %s = %g\n", q.key, v);
                CHECK(sound);
            }
        art::Scene s;
        art::Node base;
        base.name = "Cuarto"; base.unit = true;
        const art::Id r = s.add(base);
        art::setBuilding(s, r, room);
        art::Node ball;
        ball.name = "bola"; ball.shape = {art::ShapeType::Sphere, {0.3, 0.3, 0.3}, 24, {}}; ball.local.pos = {0, 0, 1.2}; ball.unit = true;
        const art::Id b = s.add(ball);
        s.lights.push_back({});
        art::Camera c;
        for (const art::Vec3& eye : {art::Vec3{0, -9, 1.2}, art::Vec3{0, 9, 1.2}, art::Vec3{9, 0.1, 1.2}, art::Vec3{-9, 0.1, 1.2}, art::Vec3{0.1, 0, 9}, art::Vec3{0, -1.5, 1.2}}) {
            c.pose = art::Camera::lookAt(eye, {0, 0, 1.2}, std::fabs(eye.z) > 5 ? art::Vec3{0, 1, 0} : art::Vec3{0, 0, 1});
            CHECK(art::pick(s, c, 100, 100, 50, 50).node == b);              // se ve la bola desde cualquier lado
            CHECK(art::pointsSeen(s, c, {{art::Vec3{0, 0, 1.2} + art::normalized(eye - art::Vec3{0, 0, 1.2}) * 0.31, b}})[0]);
        }
        c.pose = art::Camera::lookAt({0, -9, 1.2}, {0, 0, 1.2});
        art::RenderSettings rs;
        rs.width = 160; rs.height = 120; rs.samples = 1; rs.threads = 1;
        const uint64_t one = art::render(s, c, styles.styles.at("realista"), rs).hash();
        rs.threads = 4;
        CHECK(art::render(s, c, styles.styles.at("realista"), rs).hash() == one);
        room.params["luz"] = 1;
        art::setBuilding(s, r, room);
        CHECK(art::render(s, c, styles.styles.at("realista"), rs).hash() != one);
        // Al insertarla, la cámara la mira entera, y lo que se añade después cae dentro
        Panel view = Panel::rectangle({0, 0, 120, 90});
        view.target = {0, 0, 1};
        view.camera.pose = art::Camera::lookAt({0, -5, 1.5}, view.target);
        art::Scene z;
        const art::Id cell = placeAsset(house, z, "objects/sala", view);
        CHECK(frameRoom(z, cell, view) && view.camera.pose.pos.y < -4 && !frameRoom(z, z.nodes().back().id, view));
        const art::Id seat = placeAsset(house, z, "objects/puf", view);
        const art::Vec3 at = z.worldMatrix(seat).translation();
        CHECK(std::fabs(at.x) < 2.8 && std::fabs(at.y) < 2.3 && std::fabs(at.z) < 0.02);
        CHECK(throws([&] { art::Building::fromJson(art::Json::parse(R"({"kind": "habitacion", "params": {"pisos": 2}})")); }));
        // Casa de muñecas: por delante se ve dentro; por detrás, la otra fachada
        art::Building cut = art::Building::fromJson(art::Json::parse(R"({"params": {"corte": 1}})"));
        size_t open = 0;
        for (const art::Node& n : art::buildingNodes(cut)) open += n.cut != art::Node::Cut::No;
        CHECK(open >= 5);
    }

    // Animales con piel continua
    {
        size_t animals = 0;
        for (const std::string& ref : lib.list("characters")) {
            const art::Json j = lib.load(ref);
            if (j["creature"].isNull()) continue;
            ++animals;
            const art::Creature c = art::Creature::fromJson(j["creature"]);
            CHECK(art::Creature::fromJson(art::Json::parse(c.toJson().dump())).toJson().dump() == c.toJson().dump());
            CHECK(c.colors.count("pelo") == 1);
            for (const auto& p : c.parts) CHECK(p.color.empty() || c.colors.count(p.color));
            for (const auto& t : c.tints) if (!c.colors.count(t.color)) { std::printf("  %s: falta el color %s\n", ref.c_str(), t.color.c_str()); CHECK(false); }
            const auto skin = art::creatureSkin(c);
            bool good = skin->pos.size() > 500 && skin->pos.size() == skin->nrm.size() && skin->pos.size() == skin->weight.size() && skin->owner.size() * 3 == skin->idx.size();
            for (size_t v = 0; v < skin->pos.size(); ++v) {
                const auto& w = skin->weight[v];
                good &= std::fabs(double(w[0] + w[1] + w[2] + w[3]) - 1) < 1e-5 && std::isfinite(skin->pos[v].x + skin->pos[v].y + skin->pos[v].z);
            }
            CHECK(good);
            CHECK(art::creatureSkin(c, 2)->pos.size() < skin->pos.size());
            // En reposo, el esqueleto coincide con el de la biblioteca y la piel no se mueve.
            art::Scene w;
            const art::Id who = lib.instantiate(w, ref, "A", {});
            const art::Rig* rig = art::rigOf(w, who, styles.rigs);
            CHECK(rig != nullptr);
            if (!rig) continue;
            w.resize(who, 1);                                    // las crías ya vienen reducidas
            const art::PosedSkin still = art::poseSkin(w, 0, w.worldMatrices());
            double off = 0;
            for (size_t v = 0; v < still.pos.size(); ++v) off = std::max(off, art::length(still.pos[v] - skin->pos[v]));
            CHECK(off < 1e-6);
            for (const auto& b : c.bones) {
                const art::Joint* q = rig->joint(b.name);
                const art::Quat now = w.find(w.findPart(b.name, who))->local.rot;
                const bool same = q && std::fabs(std::fabs(q->rest.w * now.w + q->rest.x * now.x + q->rest.y * now.y + q->rest.z * now.z) - 1) < 1e-6;
                if (!same) std::printf("  %s: el reposo de %s no coincide\n", ref.c_str(), b.name.c_str());
                CHECK(same);
            }
            // Cambiar de tamaño y volver
            w.resize(who, 2);
            art::Vec3 lo, hi, lo1, hi1;
            CHECK(w.bounds(who, lo, hi));
            w.resize(who, 1);
            CHECK(w.bounds(who, lo1, hi1) && std::fabs((hi.z - lo.z) - 2 * (hi1.z - lo1.z)) < 1e-6);
            const std::string text = art::sceneToJson(w).dump();
            CHECK(art::sceneToJson(art::sceneFromJson(art::Json::parse(text))).dump() == text);
        }
        CHECK(animals >= 20);
        std::map<std::string, std::string> model;                // un animal por esqueleto
        for (const std::string& ref : lib.list("characters")) { const art::Json j = lib.load(ref); if (!j["creature"].isNull()) model.emplace(j.string("rig", ""), ref); }
        for (const std::string& ref : lib.list("poses")) {
            const art::Json pose = lib.load(ref);
            const auto m = model.find(pose.string("rig", ""));
            if (m == model.end()) continue;
            art::Scene w;
            const art::Id who = lib.instantiate(w, m->second, "A", {});
            const art::Rig& rig = *art::rigOf(w, who, styles.rigs);
            for (const art::Json& q : pose["joints"].items()) CHECK(rig.joint(q["joint"].string()) != nullptr);
            art::applyPose(w, who, rig, pose);
            for (const auto& [name, q] : rig.joints) {
                const art::Quat now = w.find(w.findPart(name, who))->local.rot, held = q.clamp(now);
                const bool inside = std::fabs(now.w * held.w + now.x * held.x + now.y * held.y + now.z * held.z) > 1 - 1e-6;
                if (!inside) std::printf("  %s: %s fuera de límites\n", ref.c_str(), name.c_str());
                CHECK(inside);
            }
            art::Vec3 lo, hi;
            CHECK(w.bounds(who, lo, hi, true));
            if (pose.number("lift", 0) == 0) { if (std::fabs(lo.z) > 1e-6) std::printf("  %s no apoya: %g\n", ref.c_str(), lo.z); CHECK(std::fabs(lo.z) < 1e-6); }
            else CHECK(lo.z > 0);
            // Una pose guardada desde la escena da lo mismo
            const art::Json saved = art::poseToJson(w, who, rig, "x", pose.string("rig", ""));
            art::Scene z;
            const art::Id again = lib.instantiate(z, m->second, "A", {});
            art::applyPose(z, again, rig, saved);
            for (const art::Node& n : w.nodes()) CHECK(z.find(n.id)->visible == n.visible);
        }
        const Comic zoo = fromRecipe(lib, art::Json::parse(R"({"title": "t", "pages": [], "scenes": [{"lamps": true, "weather": {"night": 0.9}, "lights": [{"toLight": [0.4, -0.8, 0.7]}],
            "instances": [{"asset": "objects/calle-asfalto", "name": "Calle"}, {"asset": "characters/gato", "name": "Gato", "pos": [1, -1, 0], "pose": "gato-sentado", "size": 1.5, "creature": {"coat": 3, "colors": {"pelo": "#ffffff", "dibujo": "#000000"}}},
                {"asset": "characters/aguila", "name": "A", "pos": [-1, 0, 1], "pose": "ave-planeando", "creature": {"colors": {"alas": "#203040"}}}, {"asset": "objects/farola", "name": "F", "pos": [0, 1, 0]}, {"asset": "objects/coche-policia", "name": "C", "pos": [-3, 2, 0], "euler": [0, 0, 40]}],
            "cameras": [{"eye": [1, -6, 1.6], "target": [0, 0, 1], "fovDeg": 44}]}]})"), *styles.fonts);
        const art::Scene& w = zoo.project.scenes[0];
        const art::Id cat = w.findByName("Gato"), eagle = w.findByName("A");
        CHECK(w.find(cat)->creature->coat == 3 && w.find(cat)->size == 1.5 && w.lamps);
        CHECK(w.find(w.findPart("ala_abierta_izq", eagle))->visible && !w.find(w.findPart("ala_plegada_izq", eagle))->visible && w.find(w.findPart("ala_abierta_izq", eagle))->color.b == 64);
        const art::Scene same = art::sceneFromJson(art::Json::parse(art::sceneToJson(w).dump()));
        CHECK(same.lamps && same.find(same.findByName("bombilla"))->lamp && same.find(same.findByName("bombilla"))->lamp->cone == 150);
        art::Scene dark = w;
        dark.lamps = false;
        CHECK(art::sceneToJson(dark).dump().find("\"lamps\"") == std::string::npos);
        for (const char* st : {"realista", "linea-clara", "manga", "noir"}) {
            art::RenderSettings rs;
            rs.width = 220; rs.height = 160; rs.samples = 1; rs.threads = 1;
            const art::Image one = art::render(w, w.cameras[0], styles.styles.at(st), rs), off = art::render(dark, w.cameras[0], styles.styles.at(st), rs);
            rs.threads = 5;
            CHECK(art::render(same, w.cameras[0], styles.styles.at(st), rs).hash() == one.hash());
            double lit = 0, unlit = 0;
            for (const uint8_t v : one.rgb) lit += v;
            for (const uint8_t v : off.rgb) unlit += v;
            if (!(lit > unlit * 1.005)) std::printf("  %s: %g frente a %g\n", st, lit, unlit);
            CHECK(lit > unlit * 1.005);                           // las luces aclaran la noche
        }
        // Boca, párpados y orejas: un gesto no toca el cuerpo y una pose no toca el gesto
        CHECK(lib.list("gestures").size() >= 14);
        for (const auto& [kind, ref] : model) {
            art::Scene v;
            const art::Id who = lib.instantiate(v, ref, "A", {});
            const art::Rig& rig = *art::rigOf(v, who, styles.rigs);
            const auto turned = [&](const char* part, const art::Scene& from) {
                const art::Quat p = v.find(v.findPart(part, who))->local.rot, q = from.find(from.findPart(part, who))->local.rot;
                return 1 - std::fabs(p.w * q.w + p.x * q.x + p.y * q.y + p.z * q.z);
            };
            if (!v.find(who)->creature || v.find(who)->creature->mouth.wide <= 0) { std::printf("  %s no abre la boca\n", ref.c_str()); CHECK(false); continue; }
            const art::Scene rest = v;
            for (const std::string& g : lib.list("gestures")) art::applyGesture(v, who, rig, lib.load(g));
            art::applyGesture(v, who, rig, lib.load("gestures/04-rugiendo"));
            CHECK(turned("mandibula", rest) > 0.004 && turned("cuerpo", rest) < 1e-12);
            const art::Scene roar = v;
            std::string pose;
            for (const std::string& p : lib.list("poses")) if (lib.load(p).string("rig", "") == kind) pose = p;
            art::applyPose(v, who, rig, lib.load(pose));
            CHECK(turned("mandibula", roar) < 1e-12 && turned("parpado_izq", roar) < 1e-12);
            const art::Json kept = art::poseToJson(v, who, rig, "x", kind);
            for (const art::Json& q : kept["joints"].items()) CHECK(q["joint"].string() != "mandibula");
            art::applyGesture(v, who, rig, lib.load("gestures/08-dormido"));
            CHECK(turned("parpado_izq", roar) > 0.01 && turned("parpado_der", roar) > 0.01);
        }
        {   // tamaño de la cabeza: ida y vuelta, y se conserva al guardar el animal
            art::Scene v;
            const art::Id who = lib.instantiate(v, "characters/gato", "A", {});
            const auto eye = [&] { return v.worldMatrix(v.findPart("ojo_izq", who)).translation(); };
            const art::Vec3 e0 = eye();
            art::Creature big = *v.find(who)->creature;
            big.head = 1.8;
            art::setCreature(v, who, big);
            const art::Vec3 e1 = eye();
            CHECK(art::length(e1 - e0) > 0.02 && v.find(v.findPart("ojo_izq", who))->shape.dims.x > 0.015 * 0.5);
            const art::Json saved = art::creatureAsset(v, who, "Cabezón");
            CHECK(saved["creature"].number("head", 1) == 1.8);
            big.head = 1;
            art::setCreature(v, who, big);
            CHECK(art::length(eye() - e0) < 1e-9);
            art::Scene z;
            const art::Id cub = lib.instantiate(z, "characters/gatito", "B", {});
            CHECK(z.find(cub)->size == 0.5 && z.find(cub)->creature->head == 1.5);
            CHECK(art::creatureAsset(z, cub, "x").number("size", 1) == 0.5);
        }
        // Un animal propio se guarda y se vuelve a insertar igual
        const art::Json own = art::creatureAsset(w, cat, "Mío");
        const art::Creature copy = art::Creature::fromJson(own["creature"]);
        CHECK(copy.coat == 3 && own["pieces"].items().size() >= 10 && own.string("rig", "") == "gato");
        for (const auto m : {art::Method::Loomis, art::Method::Bridgman}) CHECK(art::constructionLines(w, m, w.cameras[0]).size() > 20);
    }

    // Textos
    const art::FontBook& fonts = *styles.fonts;
    CHECK(fonts.has("Comic Neue") && fonts.has("Comic Neue Bold") && fonts.has("Bangers"));
    const auto font = fonts.get("Comic Neue");
    CHECK(fonts.get("una fuente que no existe") != nullptr);
    CHECK(!font->glyph(U'\u00f1').outline.empty() && !font->glyph(U'\u00bf').outline.empty() && font->glyph(U' ').outline.empty());
    const auto one1 = art::layoutText(*font, "Hola mundo", 4, 0, 0, 1), two = art::layoutText(*font, "Hola mundo", 4, one1.width * 0.7, 0, 1);
    CHECK(one1.lines == 1 && two.lines == 2 && two.width < one1.width && two.height > one1.height);
    CHECK(art::layoutText(*font, "a\n\nb", 4, 50, 0, 1).lines == 3 && art::layoutText(*font, "", 4, 50, 0, 1).lines == 1);
    CHECK(art::layoutText(*font, "supercalifragilistico", 4, 8, 0, 1).width <= 8);
    CHECK(art::layoutText(*font, one1.width > 0 ? "Hola mundo" : "", 4, one1.width + 1e-6, 0, 1).lines == 1);
    CHECK(art::decodeUtf8("\xff" "a\xc3") == U"\uFFFDa\uFFFD");
    for (const Balloon b : {Balloon::Speech, Balloon::Thought, Balloon::Shout, Balloon::Whisper, Balloon::Caption, Balloon::None}) {
        Text t = Text::make(b, {20, 20, 40, 10});
        t.fit(fonts);
        t.angle = 90;
        CHECK(!textShapes(t, fonts).empty() && t.contains({40, 20 + t.box.h / 2}));
        CHECK(t.contains({40, 20 + t.box.h / 2 + 15}) && !t.contains({55, 20 + t.box.h / 2 + 15}));  // girado: alto y estrecho
    }
    {   // un cuadrado de 10 x 10 mm cubre exactamente 100 píxeles, también si se solapa consigo mismo
        art::Image im;
        im.width = im.height = 30;
        im.rgb.assign(2700, 255);
        const art::Polyline sq{{5.5, 5.5}, {15.5, 5.5}, {15.5, 15.5}, {5.5, 15.5}};
        paint(im, {{sq, sq}, {0, 0, 0}, 0, true}, 1, 0, 0);
        double dark = 0;
        for (const uint8_t v : im.rgb) dark += (255 - v) / 255.0 / 3;
        CHECK(std::fabs(dark - 100) < 0.5 && im.rgb[(10 * 30 + 10) * 3] == 0);
    }

    {   // vectorización: anillo de radios 60 y 30 y un cuadrado; se mide el área de las curvas
        art::Image im;
        im.width = 300; im.height = 200;
        im.rgb.assign(180000, 255);
        for (int y = 0; y < 200; ++y)
            for (int x = 0; x < 300; ++x) {
                const double q = (x + 0.5 - 80) * (x + 0.5 - 80) + (y + 0.5 - 100) * (y + 0.5 - 100);
                uint8_t* v = &im.rgb[size_t(y * 300 + x) * 3];
                if (q < 3600 && q > 900) v[0] = 0;
                if (x >= 180 && x < 280 && y >= 50 && y < 150) v[1] = 0;
            }
        std::vector<art::Region> z;
        CHECK(art::vectorize(im, nullptr, 1.0, 10, z) && z.size() == 3);
        const auto area = [](const art::CurvePath& c) {
            double a = 0;
            art::Point s = c.start;
            const auto to = [&](art::Point e) { a += (s.x * e.y - e.x * s.y) / 2; s = e; };
            for (const auto& g : c.segments) {
                const art::Point o = s;
                for (int i = 1; g.curve && i < 16; ++i) {
                    const double t = i / 16.0, u = 1 - t, a0 = u * u * u, a1 = 3 * u * u * t, a2 = 3 * u * t * t, a3 = t * t * t;
                    to({a0 * o.x + a1 * g.c1.x + a2 * g.c2.x + a3 * g.end.x, a0 * o.y + a1 * g.c1.y + a2 * g.c2.y + a3 * g.end.y});
                }
                to(g.end);
            }
            return a;
        };
        double square = 0, ring = 0;
        size_t holes = 0, straight = 0;
        for (const art::Region& r : z)
            for (const art::CurvePath& c : r.paths) {
                if (r.color.g == 0) { square += area(c); for (const auto& s : c.segments) straight += !s.curve; }
                if (r.color.r == 0) { ring += area(c); holes += area(c) < 0; }
            }
        CHECK(std::fabs(square - 10000) < 1 && straight >= 4);
        CHECK(holes == 1 && std::fabs(ring - art::kPi * 2700) < 0.015 * art::kPi * 2700);
        CHECK(!art::vectorize(im, nullptr, 1.0, 2, z) && z.empty());
        std::vector<uint8_t> skip(60000, 1);
        CHECK(art::vectorize(im, &skip, 1.0, 10, z) && z.empty());
    }
    {   // PDF vectorial: válido, reproducible y sin paneles convertidos en imagen
        Comic v = d;
        v.pages.resize(2);
        int raster = 0;
        const auto make = [&] { art::PdfWriter w("x"); w.addPage(vectorPage(v, 1, styles, 3.2, 100, &raster), 168, 260, 3.2); return w.finish(); };
        const std::string a = make();
        CHECK(raster == 0 && a == make() && a.find("/ShadingType 2") != std::string::npos && a.find("/Luminosity") != std::string::npos);
    }

    {   // imágenes incluidas en el cómic
        const std::string jpg = testJpeg(80, 40, 0), turned = testJpeg(80, 40, 6);
        art::Bitmap b = art::decodeImage(jpg);
        CHECK(b.width == 80 && b.height == 40 && !b.alpha && b.jpegChannels == 3 && b.rgba[0] > 240 && b.rgba[79 * 4 + 2] > 240);
        b = art::decodeImage(turned);  // 6: girar 90 grados a la derecha, lo izquierdo queda arriba
        CHECK(b.width == 40 && b.height == 80 && b.jpegChannels == 0 && b.rgba[0] > 240 && b.rgba[(79 * 40) * 4 + 2] > 240);
        art::Image tiny;
        tiny.width = 4; tiny.height = 2;
        tiny.rgb.assign(24, 100);
        const std::string png = art::pngEncode(tiny, 72);
        CHECK(art::decodeImage(png).rgba[5] == 100 && std::string(art::imageExtension(png)) == ".png");
        CHECK(throws([&] { art::decodeImage("GIF89a......"); }) && throws([&] { art::decodeImage(png.substr(0, png.size() / 2)); }));
        for (size_t i = 0; i < jpg.size(); i += 3) { std::string q = jpg; q[i] = char(q[i] ^ 0x5a); throws([&] { art::decodeImage(q); }); }
        for (size_t i = 0; i < jpg.size(); i += 5) throws([&] { art::decodeImage(jpg.substr(0, i)); });

        Comic v = Comic::create({});
        const std::string name = v.addAsset(jpg);
        CHECK(v.addAsset(jpg) == name && v.assets.size() == 1);
        v.addAsset(png);  // no se usa: no debe guardarse
        Picture q = v.placePicture(name, {20, 30, 60, 60});
        CHECK(eq(q.box.w, 60) && eq(q.box.h, 30) && eq(q.box.y, 45) && eq(v.resolution(q), 80 / 60.0 * 25.4));
        v.pages[1].pictures.push_back(q);
        save(v, tmp);
        const Comic w = load(tmp);
        CHECK(w.assets.size() == 1 && w.assets.at(name)->bytes == jpg && w.pages[1].pictures.size() == 1);
        ComposeOptions z;
        z.dpi = 50.8; z.bleed = false;  // 2 píxeles por mm
        const auto pixel = [&](const Comic& s, double x, double y) { const art::Image i = composePage(s, 1, styles, z); const uint8_t* o = &i.rgb[(size_t(y * 2) * size_t(i.width) + size_t(x * 2)) * 3]; return art::Color{o[0], o[1], o[2]}; };
        CHECK(pixel(w, 30, 60).r > 240 && pixel(w, 30, 60).b < 20 && pixel(w, 70, 60).b > 240);
        v.pages[1].pictures[0].flip = true;
        CHECK(pixel(v, 30, 60).b > 240);
        v.pages[1].pictures[0].flip = false;
        v.pages[1].pictures[0].angle = 90;   // antihorario: lo izquierdo baja
        CHECK(pixel(v, 50, 80).r > 240 && pixel(v, 50, 40).b > 240 && v.pages[1].pictures[0].contains({50, 80}) && !v.pages[1].pictures[0].contains({30, 60}));
        v.pages[1].pictures[0].opacity = 0.5;
        const art::Color mid = pixel(v, 50, 80);
        CHECK(mid.r > 240 && mid.g > 120 && mid.g < 136);
        v.pages[1].pictures[0].behind = true;
        CHECK(pixel(v, 50, 80).g == 255);    // tapada por el panel en blanco
        art::PdfWriter pdf("x");
        v.pages[1].pictures[0].behind = false;
        pdf.addPage(vectorPage(v, 1, styles, 0, 100), 168, 260);
        const std::string out = pdf.finish();
        CHECK(out.find("/DCTDecode") != std::string::npos && out.find(jpg) != std::string::npos && out.find("/ca 0.5") != std::string::npos);
        art::fs::remove(tmp);
    }

    {   // esqueletos, poses y cinemática inversa
        using art::Vec3;
        const auto angle = [](const art::Quat& a, const art::Quat& b) { const double c = std::fabs(a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z); return c >= 1 ? 0.0 : 2 * std::acos(c); };
        const art::Library with(root / "library", art::fs::temp_directory_path() / "comic_usuario");
        const art::RigBook rigs = with.loadRigs();
        CHECK(rigs.count("humano") && rigs.count("cuadrupedo"));
        art::Scene w;
        const art::Id boy = with.instantiate(w, "characters/maniqui-nino", "", {art::Quat::euler(0, 0, 0.7), {3, -2, 0}});
        const art::Id dog = with.instantiate(w, "characters/perro", "", {});
        const art::Rig* human = art::rigOf(w, boy, rigs);
        CHECK(human == &rigs.at("humano") && art::rigOf(w, dog, rigs) == &rigs.at("cuadrupedo"));
        w.find(boy)->rig.clear();  // personaje de un proyecto antiguo
        w.find(dog)->rig.clear();
        CHECK(art::rigOf(w, boy, rigs) == human && art::rigOf(w, dog, rigs) == &rigs.at("cuadrupedo"));
        const auto part = [&](const char* n) { return w.findByName(n, boy); };
        const auto at = [&](const char* n) { return w.worldMatrix(part(n)).translation(); };
        // La postura de reposo del esqueleto es la de la biblioteca
        for (const auto& j : human->joints) if (const art::Id id = part(j.first.c_str())) CHECK(angle(j.second.rest, w.find(id)->local.rot) < 1e-6);
        // Ninguna pose incluida se sale de los límites, y todas apoyan en el suelo
        int bent = 0, floating = 0;
        for (const std::string& ref : with.list("poses")) {
            const art::Json p = with.load(ref);
            if (p.string("rig", "") != "humano" && p.string("rig", "") != "cuadrupedo") continue;    // los demás animales, más abajo
            const art::Id who = p.string("rig", "") == "humano" ? boy : dog;
            const art::Rig& rig = *art::rigOf(w, who, rigs);
            art::applyPose(w, who, rig, p);
            for (const auto& j : rig.joints)
                if (const art::Id id = w.findByName(j.first, who)) {
                    const art::Quat before = w.find(id)->local.rot;
                    if (!p.boolean("flexible", false) && angle(j.second.clamp(before), before) > 1e-3) {   // "flexible": posturas de yoga que piden más que una persona corriente
                        ++bent; std::printf("%s: %s fuera de límites\n", ref.c_str(), j.first.c_str()); }
                }
            Vec3 lo, hi;
            w.bounds(who, lo, hi);
            floating += p.number("lift", 0) == 0 && std::fabs(lo.z) > 1e-9;
        }
        CHECK(bent == 0 && floating == 0);
        for (const std::string& ref : with.list("expressions")) art::applyExpression(w, boy, *human, with.load(ref));
        // La mano llega a cualquier punto alcanzable sin mover el hombro
        art::applyPose(w, boy, *human, with.load("poses/de-pie"));
        const Vec3 shoulder = at("brazo_izq");
        const art::Mat4 frame = w.worldMatrix(part("torso"));
        double worst = 0;
        for (const Vec3 g : {Vec3{0.1, -0.25, 0.05}, Vec3{0.2, -0.1, 0.2}, Vec3{0.05, -0.2, -0.12}, Vec3{0.28, -0.05, -0.05}, Vec3{0.02, -0.18, 0.18}}) {
            const Vec3 goal = shoulder + frame.rotate(g);
            art::reach(w, boy, *human, *human->chainOf("mano_izq"), goal, true);
            worst = std::max(worst, art::length(at("mano_izq") - goal));
            CHECK(!art::limitJoint(w, part("brazo_izq"), *human) && !art::limitJoint(w, part("antebrazo_izq"), *human));
        }
        CHECK(worst < 1e-6 && art::length(at("brazo_izq") - shoulder) < 1e-12);
        // Un punto lejano: el brazo se estira hacia él
        const Vec3 away = shoulder + frame.rotate({0.3, -3, 0.2});
        art::reach(w, boy, *human, *human->chainOf("mano_izq"), away, true);
        CHECK(art::length(art::normalized(at("mano_izq") - shoulder) - art::normalized(away - shoulder)) < 1e-6);
        // El codo no se dobla al revés
        w.find(part("antebrazo_izq"))->local.rot = art::Quat::euler(1.0, 0, 0);
        CHECK(art::limitJoint(w, part("antebrazo_izq"), *human) && angle(w.find(part("antebrazo_izq"))->local.rot, {}) < 1e-6);
        // Bajar la cadera deja los pies donde estaban
        art::applyPose(w, boy, *human, with.load("poses/de-pie"));
        const Vec3 l = at("pie_izq"), r = at("pie_der"), h0 = at("cadera");
        art::moveHips(w, boy, *human, {0.02, 0.03, -0.15}, true);
        CHECK(art::length(at("pie_izq") - l) < 1e-6 && art::length(at("pie_der") - r) < 1e-6 && std::fabs(at("cadera").z - h0.z + 0.15) < 1e-12);
        CHECK(angle(w.find(part("pantorrilla_izq"))->local.rot, {}) > 0.5);
        // Reflejar dos veces devuelve la pose; guardarla y cargarla, también
        art::applyPose(w, boy, *human, with.load("poses/saludando"));
        const auto snap = [&] { std::vector<art::Quat> q; for (const auto& j : human->joints) if (const art::Id id = part(j.first.c_str())) q.push_back(w.find(id)->local.rot); return q; };
        const auto same = [&](const std::vector<art::Quat>& a, const std::vector<art::Quat>& b) { bool ok = a.size() == b.size(); for (size_t i = 0; ok && i < a.size(); ++i) ok = angle(a[i], b[i]) < 1e-6; return ok; };
        const auto wave = snap();
        art::mirrorPose(w, boy, *human);
        CHECK(!same(snap(), wave));
        art::mirrorPose(w, boy, *human);
        CHECK(same(snap(), wave));
        const art::fs::path mine = art::fs::temp_directory_path() / "comic_usuario" / "poses";
        art::fs::create_directories(mine);
        art::writeFile(mine / "mia.json", art::poseToJson(w, boy, *human, "Mía", "humano").dump());
        art::applyPose(w, boy, *human, with.load("poses/corriendo"));
        art::applyPose(w, boy, *human, with.load("poses/mia"));
        CHECK(same(snap(), wave));
        const auto all = with.list("poses");
        CHECK(std::find(all.begin(), all.end(), "poses/mia") != all.end());
        art::fs::remove_all(mine.parent_path());
    }

    // Cuerpos con piel continua
    {
        const art::Library lib(root / "library");
        for (const std::string& ref : lib.list("characters")) {
            art::Scene w;
            const art::Id who = lib.instantiate(w, ref, "", {});
            if (!w.find(who)->body) continue;
            const auto skin = art::bodySkin(*w.find(who)->body);
            // Cada prenda es una superficie cerrada o recortada por otra que la tapa; los pesos suman 1.
            bool finite = true, sums = true;
            for (size_t v = 0; v < skin->pos.size(); ++v) {
                double sum = 0;
                for (const float x : skin->weight[v]) sum += double(x);
                sums &= std::fabs(sum - 1) < 1e-5;
                finite &= std::fabs(art::length(skin->nrm[v]) - 1) < 1e-6 && art::length(skin->pos[v]) < 5;
            }
            CHECK(finite && sums && skin->owner.size() * 3 == skin->idx.size() && skin->idx.size() > 60000);
            // En su altura: de los pies a la coronilla
            const double tall = w.find(who)->body->get("altura") / 100;
            art::Vec3 lo, hi;
            CHECK(w.bounds(who, lo, hi) && hi.z - lo.z > tall * 0.98 && hi.z - lo.z < tall * (lib.load(ref).string("group", "") == "Fantasía" ? 1.35 : 1.10));
        }
        // Todas las prendas de la biblioteca sirven para cuerpos muy distintos
        bool child = false;
        for (const std::string& ref : lib.list("clothes")) {
            art::Body b;
            b.params = {{"sexo", child ? 1 : 0}, {"altura", child ? 95 : 200}, {"imc", child ? 15 : 38}, {"edad", child ? 4 : 40}};
            b.wear.push_back(lib.load(ref));
            const auto skin = art::bodySkin(b, 2);                       // con menos detalle: son muchas
            CHECK(skin->layers.size() >= 2 && skin->layers[1].tris > (b.wear[0]["parts"].isNull() ? 100u : 10u) && skin->layers[0].tris > 1000);
            child = !child;
        }
        // El JSON del cuerpo y de la cara no pierde nada
        art::Body b = *[&] { art::Scene w; return w.find(lib.instantiate(w, "characters/guerrero-armadura", "", {}))->body; }();
        b.params["cm_cintura"] = 91.5;
        CHECK(art::Body::fromJson(b.toJson()).toJson().dump() == b.toJson().dump() && b.measure("cintura") == 91.5);
        art::Face f;
        f.eyeL = 0.3; f.mouthOpen = 0.7;
        CHECK(art::faceToJson(art::faceFromJson(art::faceToJson(f))).dump() == art::faceToJson(f).dump());
        CHECK(art::faceToJson(art::Face{}).members().empty());          // lo normal no ocupa ni cambia cómics anteriores
        // Gestos: cada expresión se lee sin perder nada y da una cara distinta; rasgos fuera de rango se recortan
        {
            const auto draw = [&](const art::Json& params, const art::Face& face) {
                art::Scene w;
                const art::Id who = lib.instantiate(w, "characters/maniqui-adulto", "", {});
                art::Body q = *w.find(who)->body;
                q.wear.clear();
                q.params["sexo"] = 1;
                art::Json j = q.toJson();
                for (const auto& [key, v] : params.members()) { art::Json p = j["params"]; p.replace(key, v); j.replace("params", p); }
                art::setBody(w, who, art::Body::fromJson(j));
                w.find(who)->face = std::make_shared<const art::Face>(face);
                w.lights.push_back({});
                art::Camera c;
                c.pose = art::Camera::lookAt({0.4, -3, 1.66}, {0, 0, 1.66});
                c.fovY = art::rad(5.5);
                art::RenderSettings rs;
                rs.width = 200; rs.height = 200; rs.samples = 1;
                return art::render(w, c, styles.styles.at("linea-clara"), rs).hash();
            };
            std::map<uint64_t, std::string> seen;
            int repeated = 0;
            for (const std::string& ref : lib.list("expressions")) {
                const art::Json e = lib.load(ref);
                const art::Face face = art::faceFromJson(e["face"]);
                for (const auto& [key, v] : e["face"].members()) { const art::Json back = art::faceToJson(face); if (v.number() != back.number(key, key.rfind("eye", 0) == 0 || key == "mouthWidth" || key == "pupil" ? 1 : 0)) { ++repeated; std::printf("%s: %s\n", ref.c_str(), key.c_str()); } }
                if (!seen.insert({draw(art::Json::object(), face), ref}).second) { ++repeated; std::printf("%s se dibuja igual que otra\n", ref.c_str()); }
            }
            CHECK(repeated == 0);
            std::map<uint64_t, int> looks;
            int variants = 0;
            for (const art::BodyParam& p : art::bodyParams())
                if (std::string(p.group) == "Rasgos")
                    for (const double v : p.options.empty() ? std::vector<double>{p.lo, p.hi} : [&] { std::vector<double> a; for (size_t i = 0; i < p.options.size(); ++i) a.push_back(double(i)); return a; }()) {
                        if (v == p.def) continue;
                        CHECK(p.options.empty() || p.options.size() == size_t(p.hi) + 1);
                        art::Json o = art::Json::object();
                        o.set(p.key, v);
                        looks[draw(o, {})]++;
                        ++variants;
                    }
            CHECK(int(looks.size()) >= variants);
        }
        // Tipos de cuerpo: solo datos que existen, dentro de sus límites y distintos entre sí
        {
            std::map<std::string, int> kinds;
            int wrong = 0;
            for (const std::string& ref : lib.list("bodies")) {
                const art::Json k = lib.load(ref);
                std::string key;
                const bool child = !k["params"]["cm_cabeza"].isNull();           // estilo infantil: también cambia la cara
                for (const auto& [name, v] : k["params"].members()) {
                    key += name + v.dump();
                    if (child && name.rfind("cm_", 0) == 0) {
                        bool known = false;
                        for (const art::BodyMeasure& m : art::bodyMeasures()) known |= name == std::string("cm_") + m.key && v.number() >= m.lo && v.number() <= m.hi;
                        wrong += !known;
                        continue;
                    }
                    const auto& all = art::bodyParams();
                    const auto p = std::find_if(all.begin(), all.end(), [&, n = &name](const art::BodyParam& q) { return *n == q.key; });
                    if (p == all.end() || (!child && std::string(p->group) != "Cuerpo") || v.number() < p->lo || v.number() > p->hi) { ++wrong; std::printf("%s: %s\n", ref.c_str(), name.c_str()); }
                }
                wrong += kinds[key]++;
            }
            CHECK(wrong == 0 && kinds.size() >= 15);
            // Todas las poses de personas tienen grupo
            int loose = 0;
            for (const std::string& ref : lib.list("poses")) { const art::Json p = lib.load(ref); loose += p.string("rig", "") == "humano" && p.string("group", "").empty(); }
            CHECK(loose == 0);
        }
        // Espalda encorvada: la cabeza se adelanta y baja, los pies no se mueven y la piel sigue al cuello
        {
            art::Scene w;
            const art::Id who = lib.instantiate(w, "characters/maniqui-adulto", "", {});
            const auto head = [&] { return w.worldMatrix(w.findPart("cabeza", who)).translation(); };
            const auto top = [&] { art::Vec3 lo, hi; w.bounds(who, lo, hi, true); return std::pair{lo, hi}; };
            const art::Vec3 h0 = head();
            const auto b0 = top();
            art::Body q = *w.find(who)->body;
            const art::Body straight = q;
            q.params["encorvado"] = 1;
            art::setBody(w, who, q);
            const art::Vec3 h1 = head();
            const auto b1 = top();
            CHECK(h1.y < h0.y - 0.12 && h1.z < h0.z - 0.03 && std::fabs(b1.first.z - b0.first.z) < 1e-9);
            CHECK(std::fabs((b0.second.z - b1.second.z) - (h0.z - h1.z)) < 0.01 && b1.second.y > b0.second.y - 0.02);
            art::setBody(w, who, straight);
            CHECK(std::fabs(head().y - h0.y) + std::fabs(head().z - h0.z) < 1e-9);
            // Con el tronco ancho los brazos caídos se abren; los levantados y los cuerpos normales no cambian
            CHECK(art::armSpread(straight) == 0);
            art::Body wide = straight;
            wide.params["imc"] = 40;
            CHECK(art::armSpread(wide) > art::rad(15));
            const auto hand = [&] { return std::fabs(w.worldMatrix(w.findPart("mano_izq", who)).translation().x); };
            const double x0 = hand();
            art::setBody(w, who, wide);
            CHECK(hand() > x0 + 0.1);
            art::setBody(w, who, straight);
            CHECK(std::fabs(hand() - x0) < 0.03);
        }
        // Vestuario: cada prenda en su capa y su sitio; un conjunto cambia la ropa y respeta pelo y gafas
        {
            const comic::Wardrobe closet(lib);
            CHECK(closet.groups().size() >= 9);
            for (const comic::Garment& g : closet.all()) CHECK(!g.group.empty() && g.layer < 100);
            const auto names = [&](const art::Body& b) { std::string s; for (const art::Json& w : b.wear) s += w.string("name", "?") + ";"; return s; };
            const auto has = [&](const art::Body& b, const char* n) { return names(b).find(std::string(n) + ";") != std::string::npos; };
            const auto dress = [&](art::Body& b, const char* ref) {
                const art::Json j = lib.load(ref);
                std::vector<art::Json> all;
                for (const art::Json& w : j["wear"].items()) all.push_back(lib.resolveWear(w));
                closet.dress(b, all);
                return all.size();
            };
            art::Body b;
            for (const char* ref : {"clothes/pelo-corto", "accessories/gafas-redondas", "clothes/camisa", "clothes/zapatos"}) closet.put(b, lib.load(ref));
            const size_t police = dress(b, "outfits/policia");
            CHECK(b.wear.size() == police + 2 && has(b, "Pelo corto") && has(b, "Gafas redondas") && !has(b, "Zapatos") && has(b, "Gorra de plato"));
            for (size_t i = 1; i < b.wear.size(); ++i) CHECK(closet.of(b.wear[i - 1]).layer <= closet.of(b.wear[i]).layer);
            // Cambiar una pieza sustituye la de su sitio y no toca las demás
            CHECK(closet.put(b, lib.load("accessories/gorra")) == "Gorra de plato" && b.wear.size() == police + 2 && has(b, "Gorra") && has(b, "Placa"));
            CHECK(closet.put(b, lib.load("clothes/estetoscopio")).empty() && b.wear.size() == police + 3);
            // Apagada: la geometría es la misma que sin ella, y sigue en la lista
            {
                art::Body off = b, without = b;
                for (size_t i = 0; i < b.wear.size(); ++i)
                    if (b.wear[i].string("name", "") == "Chaleco de protección") { off.wear[i].replace("off", true); without.wear.erase(without.wear.begin() + long(i)); break; }
                CHECK(off.wear.size() == b.wear.size() && art::bodySkin(off)->pos.size() == art::bodySkin(without)->pos.size() && art::bodySkin(off)->pos.size() != art::bodySkin(b)->pos.size());
                CHECK(art::Body::fromJson(off.toJson()).toJson().dump() == off.toJson().dump());
                const art::Json mine = closet.outfit(off, "Mío");
                CHECK(mine["wear"].items().size() == police);     // sin pelo, sin gafas y sin la apagada
            }
            // Las prendas de cómics anteriores, sin grupo ni sitio, se reconocen por el nombre
            {
                art::Json old = art::Json::object();
                const art::Json shoes = lib.load("clothes/zapatos");
                for (const auto& [k, v] : shoes.members()) if (k != "group" && k != "slot" && k != "layer") old.set(k, v);
                CHECK(closet.of(old).slot == "pies");
            }
            // Todos los conjuntos: se montan, la piel tiene pesos para cada vértice y las piezas rígidas no se alejan
            for (const std::string& ref : lib.list("outfits")) {
                art::Body p;
                dress(p, ref.c_str());
                const auto k = art::bodySkin(p);
                double reach = 0;
                for (const art::Vec3& v : k->pos) reach = std::max({reach, std::fabs(v.x), std::fabs(v.y)});
                CHECK(k->weight.size() == k->pos.size() && k->bone.size() == k->pos.size() && reach < 0.85);
            }
        }
        // Coger objetos: los que van derechos no giran con la mano, y el punto de agarre queda en la palma
        {
            art::Scene w;
            const art::Id who = lib.instantiate(w, "characters/maniqui-adulto", "", {});
            const art::RigBook books = lib.loadRigs();
            art::applyPose(w, who, books.at("humano"), lib.load("poses/llevar-caja"));
            for (const std::string& ref : lib.list("objects")) {
                const art::Json j = lib.load(ref);
                for (const bool right : {true, false}) {
                    const art::Id id = lib.instantiate(w, ref, "", {});
                    const art::Id up = w.findPart("recto", id), grip = up ? up : w.findPart("agarre", id);
                    if (!grip) { w.remove(id); continue; }
                    placeInHand(w, id, who, right);
                    const art::Id other = right ? 0 : w.findPart(up ? "recto_izq" : "agarre_izq", id), used = other ? other : grip;
                    const art::Vec3 palm = w.worldMatrix(w.findPart(right ? "mano_der" : "mano_izq", who)).point({right ? 0.032 : -0.032, 0, 0.08});
                    CHECK(art::length(w.worldMatrix(used).translation() - palm) < 1e-9);
                    if (up && ref == "objects/caja-carton") CHECK(w.worldMatrix(id).rotate({0, 0, 1}).z > 0.999);
                    w.remove(id);
                }
            }
        }
        // "over" suma después de recortar
        {
            art::Body q;
            q.wear.push_back(lib.load("clothes/pelo-flequillo"));
            const auto lowest = [&](const art::Body& body) {   // hasta dónde baja el pelo sobre la frente
                const auto k = art::bodySkin(body);
                double z = 9;
                for (size_t t = k->layers[1].firstTri * 3; t < (k->layers[1].firstTri + k->layers[1].tris) * 3; ++t) {
                    const art::Vec3 v = (k->pos[k->idx[t]] - k->face.center) * (1 / k->face.unit);
                    if (std::fabs(v.x) < 0.08 && v.y < -0.2) z = std::min(z, v.z);
                }
                return z;
            };
            const double with = lowest(q);
            q.wear[0].replace("over", art::Json::array());
            CHECK(with < 0.12 && lowest(q) > 0.18);
        }

        // Un cambio de cuerpo llega a todas las escenas y respeta pose y objetos en la mano
        Comic k = Comic::create({});
        const art::Json scene = art::Json::parse(R"({"instances": [
            {"asset": "characters/guerrero-hacha", "name": "Ana", "pose": "agachado"},
            {"asset": "objects/hacha", "name": "Hacha", "parent": "Ana/mano_der"}]})");
        k.project.scenes = {lib.buildScene(scene), lib.buildScene(scene)};
        const auto person = k.people();
        CHECK(person.size() == 1 && person[0].name == "Ana" && person[0].scenes == 2);
        const auto turn = [&](size_t n) { const art::Scene& w = k.project.scenes[n]; return w.find(w.findByName("muslo_izq"))->local.rot; };
        const art::Quat bent = turn(0);
        const double before = k.project.scenes[1].worldMatrix(k.project.scenes[1].findByName("cadera")).translation().z;
        art::Body tiny = *person[0].body;
        tiny.params["altura"] = tiny.get("altura") / 2;
        k.changePerson(person[0].key, tiny);
        const art::Scene& w1 = k.project.scenes[1];
        CHECK(std::fabs(w1.worldMatrix(w1.findByName("cadera")).translation().z / before - 0.5) < 0.02);
        CHECK(std::fabs(turn(1).w - bent.w) < 1e-12 && w1.find(w1.find(w1.findByName("Hacha"))->parent)->name == "mano_der");
        k.splitPerson(1, w1.findByName("Ana"));
        CHECK(k.people().size() == 2 && k.people()[1].name == "Ana 2");
        tiny.params["altura"] = 150;
        k.changePerson(person[0].key, tiny);
        CHECK(k.project.scenes[0].find(k.project.scenes[0].findByName("Ana"))->body->get("altura") == 150 && w1.find(w1.findByName("Ana 2"))->body->get("altura") != 150);
        const art::Id again = k.placePerson(person[0].key, 1, k.pages[0].panels[0]);
        CHECK(k.project.scenes[1].find(again)->body->get("altura") == 150 && k.people()[0].scenes == 2);
        // La mano toma la forma pedida sin mover el brazo
        const art::RigBook rigs = lib.loadRigs();
        art::Scene& w0 = k.project.scenes[0];
        const art::Id ana = w0.findByName("Ana");
        const art::Quat arm = w0.find(w0.findByName("brazo_izq"))->local.rot, finger = w0.find(w0.findByName("indice1_izq"))->local.rot;
        art::applyHand(w0, ana, *art::rigOf(w0, ana, rigs), lib.load("hands/abierta"), "izq");
        CHECK(w0.find(w0.findByName("brazo_izq"))->local.rot.w == arm.w && w0.find(w0.findByName("indice1_izq"))->local.rot.w != finger.w);
        // Líneas de acción: se guardan y se pintan
        k.pages[0].panels[0].scene = 0;
        const Resources res = loadResources(root / "library");
        ComposeOptions o;
        o.dpi = 30; o.samples = 1;
        const uint64_t plain = composePage(k, 0, res, o).hash();
        k.pages[0].panels[0].effect.type = Effect::Type::Focus;
        const uint64_t lines = composePage(k, 0, res, o).hash();
        const art::fs::path file = art::fs::temp_directory_path() / "comic_personas.comic";
        save(k, file);
        const Comic q = load(file);
        art::fs::remove(file);
        {   // el escote baja por delante, y el chaleco queda por fuera de la camisa aunque sea más fino
            const art::Library lib(root / "library");
            const art::Body b = lib.makeBody(art::Json::parse(R"({"wear": ["clothes/camisa", "clothes/chaleco"]})"));
            const auto skin = art::bodySkin(b);
            CHECK(skin->collarZ(0.1, {0, -skin->neckR, 0}) < skin->collarZ(0.1, {0, skin->neckR, 0}) - 0.01);
            const auto front = [&](int wear) {      // lo más adelantado de la prenda a media altura del pecho, a un lado de los botones
                double y = 1e9;
                for (const auto& l : skin->layers) if (l.wear == wear) for (size_t t = l.firstTri * 3; t < (l.firstTri + l.tris) * 3; ++t) {
                    const art::Vec3& p = skin->pos[skin->idx[t]];
                    if (p.z > skin->hipZ + 0.15 && p.z < skin->hipZ + 0.25 && p.x > 0.05 && p.x < 0.10) y = std::min(y, p.y);
                }
                return y;
            };
            CHECK(front(1) < 0 && front(1) < front(0) - 0.002);
        }
        {   // copia de rescate: la deja un programa que ya no existe, y no se ofrece la propia
            const art::fs::path dir = art::fs::temp_directory_path() / art::pathFromUtf8("comic_rescate_\xc3\xb1");
            art::fs::remove_all(dir);
            CHECK(findRescues(dir, "x").empty());
            const std::string id = rescueId(), lost = "999999999-5";
            writeRescue(dir, id, q, {});
            writeRescue(dir, lost, q, {});
            writeRescue(dir, lost, q, dir / art::pathFromUtf8("mi c\xc3\xb3mic.comic"));      // la segunda sustituye a la primera
            const auto found = findRescues(dir, id);
            CHECK(found.size() == 1 && found[0].title == q.project.title && found[0].time > 0 && art::pathToUtf8(found[0].original.stem()) == "mi c\xc3\xb3mic");
            if (!found.empty()) { CHECK(load(found[0].copy).pages.size() == q.pages.size()); dropRescue(found[0]); }
            dropRescue(dir, id);
            CHECK(art::fs::is_empty(dir));
            art::fs::remove_all(dir);
        }
        {   // los pezones son solo de un hombre adulto, y el pectoral sobresale poco: no es un pecho femenino
            const auto of = [](double sex, double age) { art::Body b; b.params = {{"sexo", sex}, {"edad", age}, {"musculo", 1}}; return art::bodySkin(b); };
            CHECK(of(0, 30)->face.nippleR > 0 && of(1, 30)->face.nippleR == 0 && of(0, 12)->face.nippleR == 0);
        }
        for (int kind = 0; kind < 6; ++kind) for (const double size : {0.7, 1.0, 1.7}) {   // la nariz no deja un hueco detrás del caballete
            art::Body b;
            b.params = {{"nariz_forma", kind}, {"nariz", size}};
            const auto skin = art::bodySkin(b);
            for (const double up : {0.05, 0.08, 0.11}) {
                const double px = 0.0003, z = skin->face.center.z + (skin->face.noseZ + up) * skin->face.unit;
                std::vector<double> at;            // dónde cruza la piel una recta de delante atrás
                for (size_t t = skin->layers[0].firstTri * 3; t < (skin->layers[0].firstTri + skin->layers[0].tris) * 3; t += 3) {
                    const art::Vec3 &a = skin->pos[skin->idx[t]], &e = skin->pos[skin->idx[t + 1]], &c = skin->pos[skin->idx[t + 2]];
                    const double d = (e.x - a.x) * (c.z - a.z) - (e.z - a.z) * (c.x - a.x);
                    if (std::fabs(d) < 1e-15) continue;
                    const double u = ((px - a.x) * (c.z - a.z) - (z - a.z) * (c.x - a.x)) / d, v = ((e.x - a.x) * (z - a.z) - (e.z - a.z) * (px - a.x)) / d;
                    if (u >= 0 && v > 0 && u + v < 1) at.push_back((a.y + (e.y - a.y) * u + (c.y - a.y) * v) / skin->face.unit);
                }
                std::sort(at.begin(), at.end());
                CHECK(at.size() >= 2 && at[at.size() - 2] - at[0] < 0.05 && at.back() - at[0] > 0.4);
            }
        }
        {   // un cómic antiguo, sin la caída del pelo, la recupera por el nombre del peinado
            const art::Library lib(root / "library");
            Comic old = q;
            const std::string key = old.people()[0].key;
            art::Body b = *old.people()[0].body;
            art::Json hair = lib.resolveWear(art::Json("clothes/pelo-trenza")), bare = art::Json::object();
            for (const auto& [name, value] : hair.members()) if (name != "flow" && name != "tie" && name != "tail") bare.set(name, value);
            b.wear = {bare};
            old.changePerson(key, b);
            completeHair(old, lib);
            const auto now = [&] { for (const auto& p : old.people()) if (p.key == key) return p.body->wear[0]; return art::Json(); }();
            CHECK(now.string("flow", "") == "atras" && now.string("tail", "") == "trenza" && now["tie"].items().size() == 3 && completeHair(old, lib) == 0);
        }
        CHECK(lines != plain && composePage(q, 0, res, o).hash() == lines && q.people().size() == 2);
        // Todos los accesorios y marcas de la biblioteca cambian el dibujo
        {
            art::Style look = res.styles.at("realista");
            art::Camera cam;
            cam.pose = art::Camera::lookAt({0.9, -4.6, 1.2}, {0, 0, 1.0});
            cam.fovY = art::rad(26);
            art::RenderSettings rs;
            rs.width = 90; rs.height = 150; rs.dpi = 40; rs.samples = 1;
            const auto shot = [&](const art::Body& body) {
                art::Scene w;
                const art::Id id = lib.instantiate(w, "characters/voleibolista-rapado", "", {});
                art::setBody(w, id, body);
                w.lights.push_back({});
                return art::render(w, cam, look, rs).hash();
            };
            art::Body bare;
            const uint64_t plain0 = shot(bare);
            for (const std::string& ref : lib.list("accessories")) {
                art::Body x = bare;
                x.wear.push_back(lib.load(ref));
                const auto worn = art::bodySkin(x);  // algunos son más pequeños que un píxel
                CHECK(worn->layers.size() > 1 && worn->layers.back().tris > 8);
            }
            for (const std::string& ref : lib.list("marks")) {
                art::Body x = bare;
                art::Json m = lib.load(ref);
                m.replace("bone", "torso"); m.replace("size", 25.0);
                x.marks.push_back(m);
                CHECK(shot(x) != plain0);
            }
            // Un miembro que falta desaparece con lo que cuelga de él; el resto no se mueve
            art::Body x = bare;
            x.missing = {"antebrazo_izq"};
            const auto cut = art::bodySkin(x);
            bool clean = true;
            for (const uint8_t o : cut->owner) clean &= cut->bones[o].name != "mano_izq" && cut->bones[o].name != "antebrazo_izq";
            CHECK(clean && shot(x) != plain0);
            // Una imagen propia: orientación, archivo, copia entre proyectos e imagen perdida
            art::Image im;
            im.width = 8; im.height = 4;
            im.rgb.resize(96);
            for (size_t p = 0; p < 32; ++p) im.rgb[p * 3 + (p % 8 < 4 ? 0 : 2)] = 255;     // rojo a la izquierda, azul a la derecha
            const std::string bytes = art::pngEncode(im, 72), name = art::assetName(bytes);
            art::Body y = bare;
            y.images[name] = std::make_shared<const art::Asset>(art::Asset{bytes, art::decodeImage(bytes)});
            for (const char* bone : {"torso", "muslo_izq", "muslo_der", "cabeza"}) {
                art::Body z = y;
                art::Json m = art::Json::object();
                m.set("image", name); m.set("bone", bone); m.set("size", 12.0); m.set("opacity", 1.0); m.set("along", 0.6);
                z.marks = {m};
                Comic q2 = Comic::create({});
                art::Scene w;
                const art::Id id = lib.instantiate(w, "characters/voleibolista-rapado", "", {});
                art::setBody(w, id, z);
                w.lights.push_back({});
                q2.project.scenes = {w};
                const art::fs::path f2 = art::fs::temp_directory_path() / "comic_tatuaje.comic";
                save(q2, f2);
                const Comic back = load(f2);
                art::fs::remove(f2);
                art::Camera front;
                front.pose = art::Camera::lookAt({0, -5, 1}, {0, 0, 1});
                front.fovY = art::rad(24);
                art::RenderSettings r2;
                r2.width = 200; r2.height = 300; r2.dpi = 40; r2.samples = 1;
                const art::Image a = art::render(back.project.scenes[0], front, look, r2);
                CHECK(a.hash() == art::render(q2.project.scenes[0], front, look, r2).hash());
                double red = 0, blue = 0, nr = 0, nb = 0;
                for (int yy = 0; yy < 300; ++yy) for (int xx = 0; xx < 200; ++xx) {
                    const uint8_t* c = &a.rgb[(size_t(yy) * 200 + size_t(xx)) * 3];
                    if (c[0] > 110 && c[1] < 60 && c[2] < 60) { red += xx; ++nr; }
                    if (c[2] > 110 && c[1] < 60 && c[0] < 60) { blue += xx; ++nb; }
                }
                CHECK(nr > 3 && nb > 3 && red / nr < blue / nb);       // no sale en espejo
                art::Body lost = z;
                lost.images.clear();
                CHECK(shot(lost) == plain0);
            }
        }
        // Unir elementos y cambiar su tamaño
        {
            art::Scene w = lib.buildScene(art::Json::parse(R"({"instances": [
                {"asset": "characters/pirata", "name": "P"}, {"asset": "characters/maniqui-nino", "name": "N", "pos": [2, 0, 0]},
                {"asset": "objects/espada", "name": "E", "pos": [1, 0, 0]}, {"asset": "objects/chispas", "name": "C", "pos": [3, 0, 0]},
                {"asset": "characters/perro", "name": "D", "pos": [-2, 0, 0]}]})"));
            const art::Id P = w.findByName("P"), N = w.findByName("N"), E = w.findByName("E"), C = w.findByName("C"), D = w.findByName("D");
            const auto place = [&](art::Id id) { return w.worldMatrix(id).translation(); };
            const auto same = [](const art::Vec3& a, const art::Vec3& b) { return art::length(a - b) < 1e-9; };
            // La espada en la mano y las chispas en la punta: siguen al brazo
            placeInHand(w, E, P, true);
            CHECK(w.find(w.find(E)->parent)->name == "mano_der" && w.unitOf(w.findByName("filo")) == E && w.unitOf(E) == E && w.unitOf(w.find(E)->parent) == P);
            const art::Vec3 tip = w.worldMatrix(w.findByName("filo")).point({0, 0, 0.3});
            w.attach(C, w.findByName("filo"), &tip);
            CHECK(same(place(C), tip));
            const art::Vec3 was = place(C);
            const art::Rig& human = *art::rigOf(w, P, res.rigs);
            art::applyPose(w, P, human, lib.load("poses/saludando"));
            CHECK(art::length(place(C) - was) > 0.1);
            // Soltar no lo mueve
            const art::Vec3 here = place(C);
            w.attach(C, 0);
            CHECK(same(place(C), here) && w.find(C)->parent == 0);
            w.attach(C, w.findByName("filo"));
            CHECK(same(place(C), here));
            CHECK(throws([&] { w.attach(P, w.findByName("filo")); }) && throws([&] { placeInHand(w, P, P, true); }));
            // Tamaño: crecen las medidas, las distancias y lo unido; volver a 1 lo deja igual
            const auto span = [&](art::Id id) { art::Vec3 lo, hi; w.bounds(id, lo, hi, true); return art::length(hi - lo); };
            const double sword = span(E), sparks = span(C);
            const art::Vec3 grip = place(E), gap = place(C) - grip;
            w.resize(E, 2);
            CHECK(std::fabs(span(E) / sword - 2) < 1e-6 && std::fabs(span(C) / sparks - 2) < 1e-6 && same(place(E), grip) && same(place(C) - grip, gap * 2) && w.find(C)->size == 2);
            w.resize(E, 1);
            CHECK(std::fabs(span(E) / sword - 1) < 1e-9 && same(place(C) - grip, gap));
            w.resize(D, 1.5);
            const auto& dog = *art::rigOf(w, D, res.rigs);
            art::applyPose(w, D, dog, art::Json::parse(R"({"joints": []})"));
            art::Vec3 lo, hi;
            CHECK(w.bounds(D, lo, hi) && std::fabs(lo.z) < 1e-6 && throws([&] { w.resize(P, 2); }) && throws([&] { w.resize(E, 0); }));
            for (const char* ball : {"objects/balon-voleibol", "objects/estela"}) {    // y, z son proporciones o grados
                const art::Id b = lib.instantiate(w, ball, "B", {{}, {5, 5, 0}});
                const double before = span(b);
                w.resize(b, 3);
                CHECK(std::fabs(span(b) / before - 3) < 1e-3);
                w.remove(b);
            }
            // Un niño a hombros del pirata conserva su propio esqueleto y su pose
            const art::Vec3 up = place(w.findPart("cabeza", P)) + art::Vec3{0, 0.1, 0.1};
            w.attach(N, w.findPart("torso", P), &up);
            const art::Quat arm = w.find(w.findPart("brazo_izq", N))->local.rot;
            art::applyPose(w, P, human, lib.load("poses/corriendo"));
            CHECK(w.find(w.findPart("brazo_izq", N))->local.rot.w == arm.w && w.findPart("brazo_izq", N) != w.findPart("brazo_izq", P));
            art::setBody(w, P, *w.find(P)->body);
            size_t skins = 0;
            for (size_t i2 = 0; i2 < w.nodes().size(); ++i2) if (w.nodes()[i2].body) { ++skins; const auto k = art::poseSkin(w, i2, w.worldMatrices()); for (const uint32_t n2 : k.nodeOf) CHECK(w.unitOf(w.nodes()[n2].id) == w.nodes()[i2].id); }
            CHECK(skins == 2);
            // Se guarda
            const art::Scene back = art::sceneFromJson(art::Json::parse(art::sceneToJson(w).dump()));
            CHECK(art::sceneToJson(back).dump() == art::sceneToJson(w).dump() && back.unitOf(back.findByName("chispa0")) == C && back.find(D)->size == 1.5);
            // Un archivo sin la marca de conjunto la recupera al abrirse
            art::Scene old = w;
            for (const art::Node& n2 : w.nodes()) old.find(n2.id)->unit = false;
            std::string before = art::sceneToJson(old).dump();
            const size_t mark = before.find("\"groups\": true,");
            CHECK(mark != std::string::npos);
            before.erase(mark, 15);                                // como los escribían las versiones anteriores
            old = art::sceneFromJson(art::Json::parse(before));
            CHECK(art::sceneToJson(old).dump() == art::sceneToJson(w).dump() || (old.unitOf(old.findByName("chispa0")) == C && old.unitOf(old.findByName("filo")) == E));
        }
        // Edificios configurables
        {
            // Paredes con huecos: superficie exacta y normales hacia fuera
            const auto area = [](const art::Shape& q) {
                const art::Mesh m = art::buildMesh(q);
                double front = 0; bool good = !m.idx.empty();
                for (size_t t = 0; t < m.idx.size(); t += 3) {
                    const art::Vec3 a = m.pos[m.idx[t]], c2 = art::cross(m.pos[m.idx[t + 1]] - a, m.pos[m.idx[t + 2]] - a);
                    good &= art::dot(c2, m.nrm[m.idx[t]]) >= 0;
                    if (m.nrm[m.idx[t]].y < -0.5) front += art::length(c2) / 2;
                }
                return good ? front : -1;
            };
            art::Shape wall{art::ShapeType::Slab, {1, 0.2, 1}, 4, std::make_shared<const art::Contours>(art::Contours{{{0, 0}, {10, 0}, {10, 4}, {5, 6}, {0, 4}}, {{1, 0}, {2, 0}, {2, 2}, {1, 2}}, {{4, 1}, {4, 2}, {5, 2.5}, {6, 2}, {6, 1}}})};
            CHECK(std::fabs(area(wall) - (50 - 2 - 2.5)) < 1e-9);
            wall.dims = {2, 0.2, 3};
            CHECK(std::fabs(area(wall) - 6 * 45.5) < 1e-6);

            std::vector<std::string> houses;
            for (const std::string& ref : lib.list("objects")) { const art::Json j = lib.load(ref); if (!j["building"].isNull()) houses.push_back(ref); }
            CHECK(houses.size() >= 17);
            size_t most = 0;
            const auto sound = [&](const art::Building& b) {
                const auto nodes = art::buildingNodes(b);
                most = std::max(most, nodes.size());
                std::set<std::string> names;
                bool good = !nodes.empty();
                for (size_t k = 0; k < nodes.size(); ++k) {
                    const art::Node& n = nodes[k];
                    good &= n.parent <= k && n.made && names.insert(n.name).second && std::isfinite(n.local.pos.x + n.local.pos.y + n.local.pos.z + n.local.rot.w);
                    if (n.shape.type == art::ShapeType::None) continue;
                    good &= n.shape.dims.x > 0 && n.shape.dims.y > 0 && n.shape.dims.z > 0;
                    if (n.shape.type == art::ShapeType::Slab) good &= area(n.shape) > 0;
                }
                return good;
            };
            for (const std::string& ref : houses) {
                const art::Json source = lib.load(ref);
                const art::Building b = art::Building::fromJson(source["building"]);
                if (!b.kind.empty()) continue;
                bool good = sound(b);
                for (const art::BuildingParam& q : art::buildingParams())
                    for (const double v : {q.lo, q.hi}) {
                        art::Building c2 = b;
                        c2.params[q.key] = v;
                        if (std::string(q.key) == "pisos" && v > 6) c2.params[q.key] = 6;
                        const bool fine = sound(c2);
                        if (!fine) std::printf("  %s con %s = %g\n", ref.c_str(), q.key, v);
                        good &= fine;
                    }
                CHECK(good);
                CHECK(art::Building::fromJson(art::Json::parse(b.toJson().dump())).toJson().dump() == b.toJson().dump());
            }
            CHECK(throws([] { art::Building::fromJson(art::Json::parse(R"({"params": {"ancho": 9999}})")); }) && throws([] { art::Building::fromJson(art::Json::parse(R"({"params": {"xx": 1}})")); }));

            Comic w = Comic::create({});
            w.project.scenes = {lib.buildScene(art::Json::parse(R"({"lights": [{"toLight": [0.4, -0.8, 0.7]}], "instances": [
                {"asset": "objects/edificio-casa-colonial", "name": "H", "building": {"params": {"pisos": 3}, "sign": "Café Ñandú"}}, {"asset": "objects/balon-voleibol", "name": "B"}]})"))};
            art::Scene& z = w.project.scenes[0];
            const art::Id H = z.findByName("H"), B = z.findByName("B"), door = z.findByName("puerta frente 1"), high = z.findByName("ventana frente piso 3 1");
            CHECK(door && high && z.unitOf(door) == H && art::openingOf(z, z.findByName("puerta frente 1 · marco")) == door && !art::openingOf(z, z.findByName("tejado")) && z.findByName("letra 4.3"));
            // Al cambiarlo se conservan los identificadores, y lo unido a una pieza que desaparece no se pierde
            z.attach(B, high);
            art::Building b = *z.find(H)->building;
            b.open["puerta frente 1"] = 1;
            art::setBuilding(z, H, b);
            CHECK(z.findByName("puerta frente 1") == door && art::openness(z, door) == 1 && art::openness(z, high) == 0 && z.find(B)->parent == high);
            const art::Vec3 where = z.worldMatrix(B).translation();
            b.params["pisos"] = 1;
            art::setBuilding(z, H, b);
            CHECK(!z.find(high) && z.find(B) && z.find(B)->parent == H && art::length(z.worldMatrix(B).translation() - where) < 1e-9);
            // Guardado: solo la descripción y los nombres; al abrir sale idéntico
            Panel& p = w.pages[1].panels[0];
            p.scene = 0;
            p.camera.pose = art::Camera::lookAt({12, -20, 6}, {0, 0, 3});
            z.attach(B, door);
            z.resize(H, 0.5);
            const uint64_t before = composePage(w, 1, res, o).hash(), key = sceneKey(w, p);
            const art::fs::path f4 = art::fs::temp_directory_path() / "comic_casa.comic";
            save(w, f4);
            const Comic back = load(f4);
            art::fs::remove(f4);
            CHECK(composePage(back, 1, res, o).hash() == before && sceneKey(back, back.pages[1].panels[0]) == key && back.project.scenes[0].find(B)->parent == door && art::sceneToJson(z).dump().find("\"slab\"") == std::string::npos);
            // El tamaño se mantiene al seguir cambiando el edificio
            art::Vec3 lo, hi, lo2, hi2;
            z.bounds(H, lo, hi, true);
            art::setBuilding(z, H, b);
            z.bounds(H, lo2, hi2, true);
            CHECK(art::length(hi - hi2) < 1e-9 && hi.z < 4);
            z.resize(H, 1);
            z.bounds(H, lo2, hi2, true);
            CHECK(std::fabs(hi2.z - 2 * hi.z) < 1e-9);
            // Duplicar da un edificio independiente
            const art::Id copy = z.copySubtree(z, H, 0);
            b.params["ancho"] = 20;
            art::setBuilding(z, copy, b);
            CHECK(z.find(H)->building->get("ancho") == 13 && z.find(copy)->building->get("ancho") == 20 && z.findPart("puerta frente 1", copy) != door);
        }
        // Dibujo a mano
        {
            Comic w = Comic::create({});
            w.project.scenes = {lib.buildScene(art::Json::parse(R"({"skyTop": "#3060ff", "skyBottom": "#a0c0ff", "lights": [{"toLight": [0.4, -0.8, 0.7]}], "instances": [
                {"asset": "objects/caja-madera", "name": "Caja"}]})"))};
            w.pages[1].panels.resize(1);
            Panel& p = w.pages[1].panels[0];
            p.setBox({20, 20, 100, 80});
            p.scene = 0;
            p.camera.pose = art::Camera::lookAt({0.4, -6, 1.2}, {0.4, 0, 0.5});
            ComposeOptions q;
            q.dpi = 60; q.bleed = false;
            const auto at = [&](const art::Image& im, double x, double y) { const size_t i2 = (size_t(y * 60 / 25.4) * size_t(im.width) + size_t(x * 60 / 25.4)) * 3; return std::array<int, 3>{im.rgb[i2], im.rgb[i2 + 1], im.rgb[i2 + 2]}; };
            const art::Image clean = composePage(w, 1, res, q);
            const auto line = [&](Stroke base, Vec2 a, Vec2 b, double pr) {
                Pen pen(base, {});
                for (int i2 = 0; i2 <= 20; ++i2) pen.add({a.x + (b.x - a.x) * i2 / 20, a.y + (b.y - a.y) * i2 / 20}, pr);
                return pen.stroke(placement(p.sketch, p.box()));
            };
            Stroke red;
            red.color = {255, 0, 0}; red.width = 6;
            p.sketch.layers.push_back({"Retoque", true, false, {}});
            CHECK(!needsReview(w, p) && p.sketch.empty());
            addStroke(w, p, 0, line(red, {30, 30}, {110, 30}, 1));
            CHECK(!needsReview(w, p));
            const art::Image drawn = composePage(w, 1, res, q);
            CHECK(at(drawn, 70, 30) == (std::array<int, 3>{255, 0, 0}) && at(drawn, 70, 60) == at(clean, 70, 60) && at(drawn, 70, 10) == at(clean, 70, 10));
            // Se recorta con el panel
            addStroke(w, p, 0, line(red, {5, 50}, {60, 50}, 1));
            CHECK(at(composePage(w, 1, res, q), 10, 50) == (std::array<int, 3>{255, 255, 255}));
            // La presión cambia el grosor; sin ella, las puntas se afinan
            const Stroke soft = line(red, {30, 40}, {110, 40}, 0.1), mouse = line(red, {30, 40}, {110, 40}, -1);
            CHECK(soft.points[soft.points.size() / 2].w < 90 && mouse.points[mouse.points.size() / 2].w == 255 && mouse.points.front().w < 60 && mouse.points.back().w < 60);
            // El temblor se corrige sin mover los extremos
            {
                Pen pen(red, {0.6, 0.2, true, 0.15});
                for (int i2 = 0; i2 <= 200; ++i2) pen.add({30 + i2 * 0.4, 60 + (i2 % 2 ? 0.4 : -0.4)}, -1);
                const Stroke st = pen.stroke({0, 0, 1});
                int worst = 0;
                for (size_t i2 = 8; i2 + 8 < st.points.size(); ++i2) worst = std::max(worst, std::abs(st.points[i2].y - 6000));
                CHECK(worst < 12 && st.points.front().x == 3000 && std::abs(st.points.back().x - 11000) < 20);
                Pen from({}, {});
                from.straight({1, 1});
                from.straight({5, 1}, 0.8);
                CHECK(from.stroke({0, 0, 1}).points.front().w == from.stroke({0, 0, 1}).points.back().w && from.stroke({0, 0, 1}).points.back().x == 500);
                pen.straight({90, 90});
                CHECK(pen.stroke({0, 0, 1}).points.back().y == 9000);
            }
            // Un trazo que se cruza consigo mismo no se oscurece dos veces
            {
                const Panel keep = p;
                p.sketch.layers[0].strokes.clear();
                Stroke marker; marker.color = {0, 0, 0}; marker.width = 8; marker.opacity = 0.5;
                Pen pen(marker, {0, 1, false, 0.15});
                for (int i2 = 0; i2 <= 40; ++i2) pen.add({40.0 + i2, 40}, -1);
                for (int i2 = 0; i2 <= 40; ++i2) pen.add({80.0 - i2, 40.5}, -1);
                addStroke(w, p, 0, pen.stroke(placement(p.sketch, p.box())));
                const auto a1 = at(clean, 60, 40), b1 = at(composePage(w, 1, res, q), 60, 40);
                CHECK(std::abs(b1[2] - a1[2] / 2) <= 2);
                p = keep;
            }
            // La goma solo borra en su capa y no toca la escena
            Stroke rub; rub.kind = Stroke::Kind::Erase; rub.width = 10;
            addStroke(w, p, 0, line(rub, {70, 25}, {70, 35}, 1));
            const art::Image erased = composePage(w, 1, res, q);
            CHECK(at(erased, 70, 30) == at(clean, 70, 30) && at(erased, 40, 30) == (std::array<int, 3>{255, 0, 0}));
            int raster = 0;
            vectorPage(w, 1, res, 0, 150, &raster);
            CHECK(raster == 0);
            p.sketch.layers.push_back({"Encima", true, false, {}});
            addStroke(w, p, 1, line(rub, {40, 25}, {40, 35}, 1));
            CHECK(at(composePage(w, 1, res, q), 40, 30) == (std::array<int, 3>{255, 0, 0}));
            // Área rellena
            Stroke area; area.kind = Stroke::Kind::Area; area.color = {0, 200, 0};
            {
                Pen pen(area, {0, 1, false, 0.15});
                for (const Vec2 v : {Vec2{60, 60}, Vec2{90, 60}, Vec2{90, 90}, Vec2{60, 90}}) pen.add(v, -1);
                addStroke(w, p, 1, pen.stroke(placement(p.sketch, p.box())));
            }
            CHECK(at(composePage(w, 1, res, q), 75, 75) == (std::array<int, 3>{0, 200, 0}));
            // Guardar y cargar
            const art::fs::path f3 = art::fs::temp_directory_path() / "comic_trazos.comic";
            save(w, f3);
            const Comic back = load(f3);
            art::fs::remove(f3);
            const uint64_t full = composePage(w, 1, res, q).hash();
            CHECK(composePage(back, 1, res, q).hash() == full && !needsReview(back, back.pages[1].panels[0]));
            // El dibujo sigue al panel; cambiar la escena avisa y volver atrás quita el aviso
            q.cache = std::make_shared<RenderCache>();
            CHECK(composePage(w, 1, res, q).hash() == full && composePage(w, 1, res, q).hash() == full && q.cache->hits == 1);
            p.setBox({30, 40, 100, 80});
            CHECK(!needsReview(w, p) && at(composePage(w, 1, res, q), 105, 95) != (std::array<int, 3>{0, 200, 0}));
            CHECK(at(composePage(w, 1, res, q), 85, 95) == (std::array<int, 3>{0, 200, 0}));
            p.setBox({30, 40, 50, 40});
            CHECK(at(composePage(w, 1, res, q), 57.5, 67.5) == (std::array<int, 3>{0, 200, 0}));
            art::Node* box = w.project.scenes[0].find(w.project.scenes[0].findByName("Caja"));
            box->local.pos.x += 0.1;
            CHECK(needsReview(w, p));
            box->local.pos.x = 0;
            CHECK(!needsReview(w, p));
            p.camera.fovY *= 1.1;
            CHECK(needsReview(w, p));
            p.sketch.seen = sceneKey(w, p);
            CHECK(!needsReview(w, p));
            // En el boceto solo se ven las capas marcadas
            p.draft.stage = Stage::Sketch;
            CHECK(!shown(p, p.sketch.layers[0]));
            p.sketch.layers[0].drafts = true;
            CHECK(shown(p, p.sketch.layers[0]));
            CHECK(throws([] { sketchFromJson(art::Json::parse(R"({"height": 0, "layers": []})")); }) &&
                  throws([] { sketchFromJson(art::Json::parse(R"({"height": 50, "layers": [{"strokes": [{"points": [1, 2]}]}]})")); }));

            // En blanco y negro, los textos y el borde pasan a gris; salvo que se pida lo contrario
            p.sketch = {};
            p.border.color = {200, 0, 0};
            Text t = Text::make(Balloon::Caption, {35, 45, 30, 8});
            t.text = "Hola"; t.fill = {255, 230, 60}; t.color = {0, 0, 180};
            w.pages[1].texts = {t};
            const auto gray = [&] {
                const art::Image im = composePage(w, 1, res, q);
                for (size_t i2 = 0; i2 < im.rgb.size(); i2 += 3) if (std::abs(im.rgb[i2] - im.rgb[i2 + 2]) > 12) return false;
                return true;
            };
            CHECK(gray());
            w.pages[1].texts[0].keepColor = true;
            CHECK(!gray());
            w.pages[1].texts[0].keepColor = false;
            p.draft.stage = Stage::Final;
            CHECK(!gray());
            for (const char* name : {"manga", "noir", "tinta", "boceto"}) { p.style = name; CHECK(gray()); }
        }
        // Fases del dibujo
        {
            Comic w = Comic::create({});
            w.project.scenes = {lib.buildScene(art::Json::parse(R"({"lights": [{"toLight": [0.4, -0.8, 0.7]}], "instances": [
                {"asset": "characters/pirata", "name": "P", "pose": "saludando"}, {"asset": "characters/perro", "name": "D", "pos": [1, 0, 0]},
                {"asset": "objects/caja-madera", "name": "Caja", "pos": [0, -0.8, 0]}]})"))};
            w.pages[1].panels.resize(1);
            Panel& p = w.pages[1].panels[0];
            p.scene = 0;
            p.camera.pose = art::Camera::lookAt({0.4, -6, 1.2}, {0.4, 0, 0.9});
            p.camera.fovY = art::rad(24);
            const uint64_t done = composePage(w, 1, res, o).hash();
            CHECK(guideShapes(w, p).empty());
            std::vector<uint64_t> all{done};
            for (const art::Method m : {art::Method::Loomis, art::Method::Reilly, art::Method::Bridgman})
                for (const Stage st : {Stage::Guided, Stage::Sketch, Stage::Blocks}) {
                    p.draft.stage = st; p.draft.method = m;
                    const auto lines = guideShapes(w, p);
                    bool sane = lines.size() > 30;
                    for (const Shape& q : lines) for (const auto& l : q.lines) for (const Vec2& v : l) sane &= std::fabs(v.x) < 1e4 && std::fabs(v.y) < 1e4;
                    CHECK(sane);
                    all.push_back(composePage(w, 1, res, o).hash());
                    int raster = 0;
                    vectorPage(w, 1, res, 0, 150, &raster);
                    CHECK(raster == 0);                       // el boceto también sale en vectores
                }
            std::sort(all.begin(), all.end());
            CHECK(std::unique(all.begin(), all.end()) == all.end());
            // Lo tapado no se dibuja: la caja oculta los pies, y al quitarla vuelven
            const size_t before = guideShapes(w, p).size();
            art::Scene open = w.project.scenes[0];
            open.remove(open.findByName("Caja"));
            std::swap(open, w.project.scenes[0]);
            CHECK(guideShapes(w, p).size() > before);
            std::swap(open, w.project.scenes[0]);
            // Se guarda, y la versión definitiva es idéntica a la de antes del boceto
            const art::fs::path f3 = art::fs::temp_directory_path() / "comic_fases.comic";
            save(w, f3);
            Comic back = load(f3);
            art::fs::remove(f3);
            CHECK(back.pages[1].panels[0].draft.stage == Stage::Blocks && back.pages[1].panels[0].draft.method == art::Method::Bridgman);
            CHECK(back.finish() == 1 && back.finish() == 0 && composePage(back, 1, res, o).hash() == done);
            const size_t at = back.addProcessPage(1, 0);
            CHECK(back.pages[at].panels.size() == 4 && back.pages[at].texts.size() == 4 && back.pages[at].panels[0].draft.stage == Stage::Blocks && back.pages[at].panels[3].draft.stage == Stage::Final);
            CHECK(back.setStage(Stage::Sketch) == 1 && back.pages[at].panels[0].draft.stage == Stage::Blocks && back.pages[at].panels[3].draft.stage == Stage::Final);
            save(back, f3);
            CHECK(load(f3).pages[at].panels[3].draft.step);
            art::fs::remove(f3);
            CHECK(composePage(back, at, res, o).rgb.size() > 1000);
        }
        // Un balón aplastado conserva su volumen (con un margen del 12 %)
        for (const double squash : {0.0, 0.3, 0.6, 0.8}) {
            const art::Mesh m = art::buildMesh({art::ShapeType::Ball, {1, squash, 0}, 64});
            double v = 0;
            for (size_t t = 0; t < m.idx.size(); t += 3) v += art::dot(m.pos[m.idx[t]], art::cross(m.pos[m.idx[t + 1]], m.pos[m.idx[t + 2]])) / 6;
            CHECK(std::fabs(v / (4.0 / 3 * art::kPi) - 1) < 0.12);
            if (std::fabs(v / (4.0 / 3 * art::kPi) - 1) >= 0.12) std::printf("volumen %f con %f\n", v / (4.0 / 3 * art::kPi), squash);
        }
    }

    // Selección con el ratón y proyección
    const art::Scene& s = d.project.scenes[0];
    CHECK(s.find(s.findByName("Perro"))->jointed && !s.find(s.findByName("Casa"))->jointed);
    CHECK(e.project.scenes[0].find(e.project.scenes[0].findByName("Perro"))->jointed);
    const art::Vec3 dog = s.worldMatrix(s.findByName("cuerpo")).point({0, 0, 0.2});
    const art::Vec3 p = art::projectPoint(s.cameras[1], 600, 400, dog);
    CHECK(s.isAncestor(s.findByName("Perro"), art::pick(s, s.cameras[1], 600, 400, p.x, p.y).node));
    for (const art::Vec3 v : {art::Vec3{0.3, -1.1, 2}, art::Vec3{-2, 0.4, 0.1}, art::Vec3{0.2, art::kPi / 2, 0.5}}) {
        const art::Quat q = art::Quat::euler(v.x, v.y, v.z);
        const art::Vec3 w = q.toEuler();
        CHECK(art::length(art::Quat::euler(w.x, w.y, w.z).rotate({1, 2, 3}) - q.rotate({1, 2, 3})) < 1e-7);
    }
    {   // Copiar una escena comparte sus elementos hasta que una cambia; la otra no se entera.
        art::Scene a;
        art::Node n;
        n.name = "uno";
        const art::Id one = a.add(n);
        n.name = "dos"; n.parent = one;
        const art::Id two = a.add(n);
        art::Scene b = a;
        CHECK(&a.nodes() == &b.nodes());
        const art::Node& seen = b.nodes()[0];
        a.find(one)->name = "otro";
        CHECK(&a.nodes() != &b.nodes() && b.nodes()[0].name == "uno" && seen.name == "uno" && a.nodes()[0].name == "otro");
        b.remove(two);
        CHECK(a.nodes().size() == 2 && b.nodes().size() == 1);
        const art::Scene c2 = std::move(a);
        CHECK(c2.nodes().size() == 2 && art::Scene().nodes().empty() && !art::Scene().find(1));
    }
    {   // Dibujo en 2D: igual con cualquier número de hilos, con cara y pelo trazados, y también en contornos
        art::Scene w;
        w.lights.push_back({});
        const art::Id man = lib.instantiate(w, "characters/policia-vega", "Vega", {});
        art::Pose q;
        q.pos = {1.2, 0.3, 0};
        lib.instantiate(w, "characters/infantil-nina", "Mia", q);
        q.pos = {-1.2, 0, 0};
        lib.instantiate(w, "characters/gato", "Gato", q);
        art::Camera c;
        c.pose = art::Camera::lookAt({-0.8, -5, 1.6}, {0, 0, 1.0});
        c.fovY = art::rad(32);
        for (const char* name : {"tinta-color", "boligrafo"}) {
            const art::Style& st = styles.styles.at(name);
            CHECK(st.drawing != art::Drawing::None);
            art::RenderSettings rs;
            rs.width = 420; rs.height = 340; rs.dpi = 90; rs.samples = 3; rs.threads = 1;
            const art::Image one = art::render(w, c, st, rs);
            rs.threads = 6;
            CHECK(art::render(w, c, st, rs).hash() == one.hash());
            art::Style plain = st;
            plain.drawing = art::Drawing::None;
            CHECK(art::render(w, c, plain, rs).hash() != one.hash());
            const auto ink = [&](const art::Image& im) { size_t n = 0; for (size_t i = 0; i < im.rgb.size(); i += 3) n += std::abs(im.rgb[i] - st.ink.r) + std::abs(im.rgb[i + 1] - st.ink.g) + std::abs(im.rgb[i + 2] - st.ink.b) < 40; return n; };
            CHECK(ink(one) > 600);
            std::vector<uint8_t> sky;
            rs.samples = 1; rs.sky = &sky;
            const art::Image flat = art::render(w, c, st, rs);
            std::set<uint32_t> colors;
            for (size_t i = 0; i < sky.size(); ++i) if (!sky[i]) colors.insert(uint32_t(flat.rgb[i * 3]) << 16 | uint32_t(flat.rgb[i * 3 + 1]) << 8 | flat.rgb[i * 3 + 2]);
            CHECK(colors.size() < 400);                       // colores planos: se puede convertir en contornos
            rs.sky = nullptr;
            rs.cancelled = [] { return true; };
            CHECK(art::render(w, c, st, rs).rgb.empty());
            rs.cancelled = nullptr;
            art::Camera inside = c;                            // dentro de la cabeza y en perspectiva paralela
            inside.pose = art::Camera::lookAt(w.worldMatrix(w.findPart("cabeza", man)).translation(), {0, -5, 1.5});
            CHECK(art::render(w, inside, st, rs).rgb.size() == size_t(420 * 340 * 3));
            inside = c; inside.ortho = true; inside.orthoHeight = 2.2;
            CHECK(ink(art::render(w, inside, st, rs)) > 300);
        }
        CHECK(throws([] { art::Style::fromJson(art::Json::parse(R"({"drawing": "acuarela"})")); }));
    }
    {   // Plano: todo está, nada tapa y se elige por dentro del contorno
        art::Scene w;
        const auto put = [&](const char* ref, const char* name, art::Vec3 at, double yaw = 0) { art::Pose q; q.pos = at; q.rot = art::Quat::axisAngle({0, 0, 1}, art::rad(yaw)); return lib.instantiate(w, ref, name, q); };
        const art::Id room = put("objects/dormitorio", "Cuarto", {}), house = put("objects/edificio-casa-rural", "Casa", {0, 20, 0}), man = put("characters/policia-vega", "Vega", {0, 14, 0}), cat = put("characters/gato", "Gato", {3, -5, 0}), sofa = put("objects/sofa", "Sofá", {10, 0, 0}, 30);
        const art::Id bed = w.findByName("Cama doble", room);
        const art::Plan q = art::planOf(w);
        CHECK(art::groupOf(w, bed) == bed && art::groupOf(w, w.findByName("cabeza", man)) == man);
        CHECK(q.find(room)->kind == art::PlanGroup::Kind::Room && q.find(house)->kind == art::PlanGroup::Kind::Building && q.find(man)->kind == art::PlanGroup::Kind::Person && q.find(cat)->kind == art::PlanGroup::Kind::Animal && q.find(bed) && q.find(sofa)->kind == art::PlanGroup::Kind::Object);
        for (const art::Id id : {house, man, cat, sofa, bed}) {      // la caja del plano, la misma que la de la malla
            art::Vec3 lo, hi;
            CHECK(w.bounds(id, lo, hi));
            const art::PlanGroup& g = *q.find(id);
            for (const art::PlanSide k : {art::PlanSide::Top, art::PlanSide::Front, art::PlanSide::Side}) {
                const art::Point2 a = art::onPlan(k, lo), b = art::onPlan(k, hi);
                const double e = 0.02 + 0.02 * art::length(hi - lo);
                CHECK(std::fabs(a.x - g.lo[size_t(k)].x) < e && std::fabs(a.y - g.lo[size_t(k)].y) < e && std::fabs(b.x - g.hi[size_t(k)].x) < e && std::fabs(b.y - g.hi[size_t(k)].y) < e);
            }
        }
        const auto grouped = [&](art::PlanSide k, art::Point2 p, art::Id prefer = 0) { const art::Id hit = q.pick(k, p, 0.01, prefer); return hit ? art::groupOf(w, hit) : 0; };
        CHECK(grouped(art::PlanSide::Top, {0, 14}) == man && grouped(art::PlanSide::Top, {0, 1}) == bed && grouped(art::PlanSide::Top, {10, 0}) == sofa && !grouped(art::PlanSide::Top, {50, 50}));
        CHECK(grouped(art::PlanSide::Front, {0, 1}) == man && grouped(art::PlanSide::Front, {0, 1}, house) == house);   // detrás de una casa también se alcanza
        for (const art::PlanPiece& p : q.pieces) for (const auto& h : p.hull) for (size_t i = 2; i < h.size(); ++i) CHECK((h[i - 1].x - h[0].x) * (h[i].y - h[0].y) - (h[i - 1].y - h[0].y) * (h[i].x - h[0].x) > 0);
        const art::PlanGroup& r = *q.find(room);
        CHECK(grouped(art::PlanSide::Top, {r.lo[0].x, 0}) == room && !grouped(art::PlanSide::Top, {1.5, -1.9}));     // por la pared sí; por el suelo libre, no
        w.find(house)->locked = true;
        w.find(cat)->visible = false;
        const art::Plan q2 = art::planOf(w);
        CHECK(!q2.find(cat) && q2.find(house)->locked && !q2.pick(art::PlanSide::Top, {0, 20}, 0));
        // La calle es suelo, conserva el color y la altura de cada parte, y no agranda el encuadre.
        art::Point2 lo, hi, lo2, hi2;
        CHECK(q.bounds(art::PlanSide::Top, lo, hi));
        w = {};
        const art::Id road = put("objects/calle-asfalto", "Calle", {});
        art::Plan q3 = art::planOf(w);
        CHECK(q3.find(road)->floor && q3.bounds(art::PlanSide::Top, lo, hi) && hi.x - lo.x > 150);
        std::set<int> tones;
        for (const art::PlanPiece& p : q3.pieces) { tones.insert(p.color.r * 65536 + p.color.g * 256 + p.color.b); CHECK(p.top > -0.01 && p.top < 0.2); }
        CHECK(tones.size() >= 4);
        const art::Id tower = put("objects/campanario", "Campanario", {11.7, 10.9, 0.15});
        q3 = art::planOf(w);
        CHECK(!q3.find(tower)->floor && q3.bounds(art::PlanSide::Top, lo2, hi2) && hi2.x - lo2.x < 15);
        CHECK(!q.find(sofa)->floor && !q.find(room)->floor);
        // La niebla aclara el suelo poco a poco: sin escalones de una fila a la siguiente.
        art::Scene misty;
        lib.instantiate(misty, "objects/cesped", "Suelo", {});
        misty.weather.fog = 0.5;
        art::Camera eye;
        eye.pose = art::Camera::lookAt({0, -40, 6}, {0, 0, 1});
        art::RenderSettings small_;
        small_.width = 60; small_.height = 240; small_.dpi = 30;
        const art::Image fogged = art::render(misty, eye, art::Style::fromJson(lib.load("styles/linea-clara")), small_);
        const auto grey = [&](int y) { int v = 0; for (int x = 0; x < 60; ++x) v += fogged.rgb[size_t(y * 60 + x) * 3 + 2]; return v / 60.0; };
        double jump = 0;
        for (int y = 170; y < 239; ++y) jump = std::max(jump, std::fabs(grey(y + 1) - grey(y)));
        CHECK(jump < 6 && std::fabs(grey(239) - grey(170)) > 8);
    }
    {   // Sentar
        const art::RigBook rigs = lib.loadRigs();
        const art::Json pose = lib.load("poses/sentado");
        struct Case { const char *seat, *who; double yaw; art::Vec3 at; bool front; };
        for (const Case& k : {Case{"silla", "policia-vega", 0, {0, 0, 0.5}, true}, Case{"silla", "infantil-nino", 70, {0, 0, 0.5}, true}, Case{"sofa", "ladron", -120, {0.5, 0, 0.5}, true}, Case{"cama-individual", "maniqui-adulta", 0, {0.3, 0, 0.5}, false},
                              Case{"banco-calle", "maniqui-nino", 200, {0, 0, 0.5}, true}, Case{"puf", "voleibolista-rapado", 0, {0, 0, 0.4}, true}, Case{"trona", "infantil-nina", 0, {0, 0, 0.6}, true}}) {
            art::Scene w;
            art::Pose at;
            at.pos = {3, -2, 1.5};
            at.rot = art::Quat::axisAngle({0, 0, 1}, art::rad(k.yaw));
            const art::Id chair = lib.instantiate(w, std::string("objects/") + k.seat, "", at), man = lib.instantiate(w, std::string("characters/") + k.who, "", {});
            const art::Mat4 m = w.worldMatrix(chair);
            art::Seat seat;
            const bool found = art::findSeat(w, chair, m.point(k.at), seat);
            CHECK(found);
            if (!found) continue;
            CHECK(std::fabs(seat.floor - 1.5) < 0.04 && seat.edge.z > 1.65 && seat.edge.z < 2.45);
            const art::Vec3 front = m.rotate({0, -1, 0});
            CHECK((art::dot(front, seat.forward) > 0.99) == k.front);
            art::sit(w, man, *art::rigOf(w, man, rigs), pose, seat);
            const art::Vec3 hip = w.worldMatrix(w.findPart("cadera", man)).translation(), knee = w.worldMatrix(w.findPart("pantorrilla_izq", man)).translation(), foot = w.worldMatrix(w.findPart("pie_izq", man)).translation();
            CHECK(hip.z > seat.edge.z && hip.z < seat.edge.z + 0.30);
            CHECK(art::dot(knee - hip, seat.forward) > 0.12 && art::dot(hip - seat.edge, seat.forward) < 0.02);
            CHECK(foot.z > seat.floor && foot.z < seat.edge.z);
            for (int side = 0; side < 2; ++side) {
                size_t i = 0;
                while (w.nodes()[i].id != man) ++i;
                const art::PosedSkin skin = art::poseSkin(w, i, w.worldMatrices(), 2);
                double low = 1e9;
                for (const art::Vec3& v : skin.pos) low = std::min(low, v.z);
                CHECK(low > seat.floor - 0.03);
            }
        }
        art::Scene w;
        const art::Id ball = lib.instantiate(w, "objects/farola", "", {});
        art::Seat seat;
        CHECK(!art::findSeat(w, ball, {}, seat));
    }
    {   // Habitación guardada con sus muebles, los suyos y los sueltos que tiene dentro
        const art::fs::path mine = art::fs::temp_directory_path() / "donart_habitacion";
        art::fs::remove_all(mine);
        art::fs::create_directories(mine / "objects");
        art::Scene w;
        art::Pose at;
        at.pos = {5, 3, 0};
        at.rot = art::Quat::axisAngle({0, 0, 1}, 0.7);
        const art::Id room = lib.instantiate(w, "objects/dormitorio", "Cuarto", at);
        const auto inside = [&](const char* ref, const char* name, art::Vec3 p) { art::Pose q; q.pos = w.worldMatrix(room).point(p); return lib.instantiate(w, ref, name, q); };
        const art::Id chair = inside("objects/silla", "Silla suelta", {1, -1, 0});
        inside("objects/silla", "Silla de fuera", {9, 0, 0});
        inside("characters/policia-vega", "Vega", {0, -1, 0});
        w.remove(w.findByName("Armario de dos puertas", room));
        w.find(w.findByName("Cama doble", room))->local.pos.x = 0.4;
        const std::vector<art::Id> all = art::furnitureOf(w, room);
        CHECK(all.size() == 10 && std::count(all.begin(), all.end(), chair) == 1);
        art::writeFile(mine / "objects" / "mi-cuarto.json", art::furnishedToJson(w, room, "Mi cuarto", "Mis habitaciones").dump());
        const art::Library both(root / "library", mine);
        art::Scene v;
        const art::Id again = both.instantiate(v, "objects/mi-cuarto", "", at);
        CHECK(v.find(again)->name == "Mi cuarto" && art::furnitureOf(v, again).size() == 10 && !v.findByName("Silla de fuera") && !v.findByName("Vega") && !v.findByName("Armario de dos puertas"));
        CHECK(v.find(v.find(v.findByName("Cuadro: paisaje"))->parent)->name == "pared fondo");
        for (const char* name : {"Cama doble", "Silla suelta", "Cuadro: paisaje", "Lámpara de mesa 2"}) {
            const art::Mat4 a = w.worldMatrix(w.findByName(name)), b = v.worldMatrix(v.findByName(name));
            CHECK(art::length(a.translation() - b.translation()) < 1e-9 && art::length(a.rotate({1, 2, 3}) - b.rotate({1, 2, 3})) < 1e-9 && art::groupOf(v, v.findByName(name)) == v.findByName(name));
        }
        const art::Scene back = art::sceneFromJson(art::Json::parse(art::sceneToJson(v).dump()));
        CHECK(art::sceneToJson(back).dump() == art::sceneToJson(v).dump());
        art::fs::remove_all(mine);
    }
    {   // Biblioteca con vista previa
        using comic::Section;
        const std::vector<comic::ShelfItem> all = comic::shelfItems(lib);
        CHECK(all.size() == lib.list("characters").size() + lib.list("objects").size());
        const auto of = [&](const std::string& ref) { for (const auto& i : all) if (i.ref == ref) return i; return comic::ShelfItem{}; };
        for (const auto& [ref, s] : {std::pair{"characters/maniqui-adulta", Section::People}, std::pair{"characters/elfa", Section::Fantasy}, std::pair{"characters/dragoncito", Section::Fantasy}, std::pair{"characters/unicornio-bebe", Section::Fantasy},
                                     std::pair{"characters/potro", Section::Animals}, std::pair{"characters/aguila", Section::Animals}, std::pair{"objects/huevo-dragon", Section::Fantasy}, std::pair{"objects/espada", Section::Objects}, std::pair{"objects/arbol-pino", Section::Objects},
                                     std::pair{"objects/campanario", Section::Structures}, std::pair{"objects/edificio-escuela", Section::Structures}, std::pair{"objects/dormitorio", Section::Structures}, std::pair{"objects/calle-asfalto", Section::Ground}, std::pair{"objects/cesped", Section::Ground}})
            CHECK(of(ref).section == s && !of(ref).mine);
        for (size_t s = 0; s < comic::kSections; ++s) CHECK(std::any_of(all.begin(), all.end(), [&](const auto& i) { return i.section == Section(s); }));
        CHECK(comic::plainText("ÁRBOL Ñandú Ü") == "arbol nandu u" && comic::matches(of("objects/arbol-pino"), "PÍNO arb") && !comic::matches(of("objects/arbol-pino"), "pino mesa") && comic::matches(of("objects/espada"), ""));
        const art::fs::path file = art::fs::temp_directory_path() / "donart_biblioteca" / "notas.json";
        art::fs::remove_all(file.parent_path());
        comic::ShelfNotes n = comic::loadNotes(file);
        CHECK(n.favorites.empty() && n.recent.empty());
        n.toggle("a"); n.toggle("b"); n.toggle("a"); n.used("x"); n.used("y"); n.used("x");
        comic::saveNotes(n, file);
        const comic::ShelfNotes m = comic::loadNotes(file);
        CHECK(m.favorites == std::vector<std::string>{"b"} && m.recent == (std::vector<std::string>{"x", "y"}) && m.favorite("b") && !m.favorite("a"));
        art::writeFile(file, "{estropeado");
        CHECK(comic::loadNotes(file).favorites.empty());
        art::fs::remove_all(file.parent_path());
        // Todo cabe en la vista, y lo que llena la vista es lo que se ve (no unas alas ocultas).
        for (const char* ref : {"characters/dragon-rojo", "characters/maniqui-adulto", "objects/campanario", "objects/taza"}) {
            const comic::Bench b = comic::makeBench(lib, ref, "linea-clara", 1);
            const comic::Panel& p = b.comic.pages[1].panels[0];
            const art::Image im = comic::thumbnail(b, art::Style::fromJson(lib.load("styles/linea-clara")), 64);
            int x0 = 64, x1 = -1, y0 = 64, y1 = -1;
            for (int y = 0; y < 64; ++y) for (int x = 0; x < 64; ++x) { const uint8_t* q = &im.rgb[size_t(y * 64 + x) * 3]; if (std::max({q[0], q[1], q[2]}) - std::min({q[0], q[1], q[2]}) > 40 || q[2] < 170) { x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y); } }
            CHECK(x0 > 0 && y0 > 0 && x1 < 63 && y1 < 63 && std::max(x1 - x0, y1 - y0) > 34 && b.comic.project.scenes[p.scene].find(b.root));
        }
        // Lo de la mesa pasa a la escena tal como está; otro aspecto, otro personaje.
        comic::Comic c = comic::Comic::create({});
        c.newScene(1, 0);
        comic::Panel& view = c.pages[1].panels[0];
        const uint32_t sc = view.scene;
        comic::Bench b = comic::makeBench(lib, "characters/policia-vega", "", 1);
        art::Scene& t = b.comic.project.scenes[b.comic.pages[1].panels[0].scene];
        const size_t parts = t.nodes().size();
        const art::Id one = comic::adopt(c, sc, view, t, b.root);
        CHECK(c.project.scenes[sc].nodes().size() == parts && c.people().size() == 1);
        const art::Id two = comic::adopt(c, sc, view, t, b.root);
        CHECK(c.people().size() == 1 && c.project.scenes[sc].find(two)->body && art::length(c.project.scenes[sc].find(one)->local.pos - c.project.scenes[sc].find(two)->local.pos) > 0.2);
        art::Body other = *t.find(b.root)->body;
        other.params["altura"] = 150;
        b.comic.changePerson("characters/policia-vega", other);
        const art::Id three = comic::adopt(c, sc, view, t, b.root);
        CHECK(c.people().size() == 2 && c.project.scenes[sc].find(three)->name == "Agente Vega 2" && c.project.scenes[sc].find(one)->body->get("altura") != 150);
        const std::vector<comic::Comic::Person> who = c.people();
        const comic::Bench again = comic::makeBench(who[1], "", 1);
        comic::adopt(c, sc, view, again.comic.project.scenes[again.comic.pages[1].panels[0].scene], again.root);
        CHECK(c.people().size() == 2);
        // Colores de un objeto
        const comic::Bench sword = comic::makeBench(lib, "objects/coche", "", 1);
        art::Scene w = sword.comic.project.scenes[sword.comic.pages[1].panels[0].scene];
        const auto tones = comic::objectColors(w, sword.root);
        CHECK(tones.size() > 1);
        comic::recolor(w, sword.root, tones[0], {1, 2, 3});
        const auto after = comic::objectColors(w, sword.root);
        CHECK(after.size() == tones.size() && std::any_of(after.begin(), after.end(), [](art::Color k) { return k.r == 1 && k.g == 2 && k.b == 3; }));
    }
    {   // Elegir el sitio desde arriba
        using comic::Spot;
        comic::Comic c = comic::Comic::create({});
        c.newScene(1, 0);
        comic::Panel& view = c.pages[1].panels[0];
        const uint32_t sc = view.scene;
        view.target = {0, 6, 3};
        view.camera.pose = art::Camera::lookAt({-8, -22, 7}, view.target);
        art::Scene& w = c.project.scenes[sc];
        const auto at = [](double x, double y, double z) { art::Pose q; q.pos = {x, y, z}; return q; };
        lib.instantiate(w, "objects/calle-asfalto", "Calle", {});
        const art::Id shop = lib.instantiate(w, "objects/edificio-tienda", "Tienda", at(0, 12, 0.15));
        const art::Id cab = lib.instantiate(w, "objects/coche-taxi", "Taxi", at(4, -2, 0));
        const art::Plan plan = art::planOf(w);
        const auto bench = [&](const char* ref) { comic::Bench b = comic::makeBench(lib, ref, "", 1); return std::pair{b.comic.project.scenes[b.comic.pages[1].panels[0].scene], b.root}; };
        const auto [tower, top] = bench("objects/campanario");
        const art::Plan item = comic::itemPlan(tower, top);
        using Ids = std::vector<art::Id>;
        CHECK(item.groups.size() == 1 && item.pieces.size() == item.groups[0].count && item.find(comic::kPlaced));
        CHECK(comic::clashes(plan, comic::moved(item, {{0, 6}, 0})) == Ids{shop} && comic::clashes(plan, comic::moved(item, {{4, -2}, 30})) == Ids{cab} && comic::clashes(plan, comic::moved(item, {{-14, 12}, 0})).empty());
        const auto [kennel, small_] = bench("objects/caseta");
        CHECK(comic::clashes(plan, comic::moved(comic::itemPlan(kennel, small_), {{0, 13}, 0})) == Ids{shop});       // entera, dentro de la tienda
        const auto [bank, big] = bench("objects/edificio-banco");
        const art::Plan wide = comic::itemPlan(bank, big);
        const auto& g = wide.groups[0];
        const art::Plan spun = comic::moved(wide, {{5, 7}, 90});
        CHECK(std::fabs((spun.groups[0].hi[0].x - spun.groups[0].lo[0].x) - (g.hi[0].y - g.lo[0].y)) < 1e-6 && std::fabs(spun.groups[0].lo[0].x - (5 - g.hi[0].y)) < 1e-6);
        CHECK(comic::clashes(plan, comic::moved(comic::itemPlan(w, w.findByName("Calle")), {{0, 0}, 0})).empty());      // un suelo no choca
        // El sitio propuesto está libre, fuera de la calzada y más allá de lo que se mira
        for (const char* ref : {"objects/campanario", "objects/edificio-banco", "objects/coche", "characters/maniqui-adulta"}) {
            const auto [from, root_] = bench(ref);
            const Spot s = comic::freeSpot(c, sc, view, from, root_, false);
            const art::Plan put = comic::moved(comic::itemPlan(from, root_), s);
            CHECK(comic::clashes(plan, put).empty() && std::hypot(s.at.x, s.at.y - 6) < 40);
            if (std::string(ref) != "objects/coche" && std::string(ref) != "characters/maniqui-adulta") CHECK(put.groups[0].lo[0].y > 3.9 || put.groups[0].hi[0].y < -3.9);
        }
        // Se pone ahí, girado y apoyado en la acera; nunca en un tejado
        const Spot chosen{{-14, 12}, 90};
        const art::Id one = comic::adopt(c, sc, view, tower, top, false, &chosen);
        const art::Node* n = c.project.scenes[sc].find(one);
        CHECK(std::fabs(n->local.pos.x + 14) < 1e-9 && std::fabs(n->local.pos.y - 12) < 1e-9 && std::fabs(n->local.pos.z) < 0.2 && std::fabs(c.project.scenes[sc].worldMatrix(one).rotate({0, -1, 0}).x - 1) < 1e-9);
        const Spot above{{0, 12}, 0};
        CHECK(std::fabs(c.project.scenes[sc].find(comic::adopt(c, sc, view, kennel, small_, false, &above))->local.pos.z) < 0.2);
        // La playa: del centro a la orilla hay unos 30 m
        art::Scene beach;
        lib.instantiate(beach, "objects/playa", "", {});
        art::Point2 lo, hi;
        art::planOf(beach).reachBorders(lo, hi, 20);
        CHECK(hi.y == 0);
        art::planOf(beach).reachBorders(lo, hi, 60);
        CHECK(hi.y > 33 && hi.y < 34 && lo.y == 0);
        const auto shore = art::planOf(beach);
        CHECK(std::any_of(shore.pieces.begin(), shore.pieces.end(), [](const art::PlanPiece& q) { return q.label == "mar"; }));
    }
    {   // Editor de terreno: se dibuja punto a punto
        using Tool = comic::LandEdit::Tool;
        comic::LandEdit e;
        const double r = 0.4;
        const auto click = [&](double x, double y, bool twice = false) { e.press({x, y}, r, twice); e.release(); };
        // Cerrar con doble clic: el último punto no se repite
        e.setTool(Tool::Zone);
        click(0, 0); click(6, 0); click(6, 6);
        click(0, 6); click(0, 6, true);
        CHECK(!e.drawing() && e.land().items.size() == 1 && e.land().items[0].points.size() == 4 && e.tool() == Tool::Select && e.chosen() == 0);
        // Con un clic en el primero, que se avisa al acercarse
        art::LandItem like;
        like.material = "rio";
        e.setTool(Tool::Zone); e.prepare(like);
        click(10, 0); click(16, 0);
        e.move({10.1, 0.1}, r);
        CHECK(!e.closing());                                    // aún no hay tres puntos
        click(16, 6);
        e.move({10.1, 0.1}, r);
        CHECK(e.closing());
        click(10.1, 0.1);
        CHECK(!e.drawing() && e.land().items.size() == 2 && e.land().items[1].points.size() == 3 && e.land().items[1].material == "rio" && e.land().items[1].name == "Agua de río o lago");
        e.setTool(Tool::Zone);
        click(20, 0); click(26, 0);
        CHECK(!e.finish() && !e.takeMessage().empty() && e.drawing());
        click(26, 0, true);
        CHECK(e.drawing() && e.draft().points.size() == 2);     // doble clic antes de tiempo: no pierde lo dibujado
        click(20, 5); click(26, 5);
        CHECK(!e.finish() && e.takeMessage().find("cruza") != std::string::npos);
        CHECK(e.back() && e.draft().points.size() == 3 && e.undo() && e.draft().points.size() == 2);
        e.cancel();
        CHECK(!e.drawing() && e.land().items.size() == 2);
        // Calle: se termina con doble clic y no se cierra
        art::LandItem street;
        street.material = "asfalto";
        e.setTool(Tool::Road); e.prepare(street);
        click(-20, -10); click(0, -10); click(20, -8); click(20, -8, true);
        CHECK(e.land().items.size() == 3 && e.item()->kind == art::LandItem::Kind::Road && e.item()->points.size() == 3 && e.item()->name == "Calle");
        // Paso de cebra: solo sobre una calle
        e.setTool(Tool::Crossing);
        click(3, 3);
        CHECK(e.land().items.size() == 3 && !e.takeMessage().empty());
        click(-10, -10);
        CHECK(e.land().items.size() == 4);
        // Elegir, mover puntos, añadirlos en mitad de un borde y quitarlos
        e.setTool(Tool::Select);
        click(3, 3);
        CHECK(e.chosen() == 0 && e.middles().size() == 4);
        e.press({6, 6}, r); e.drag({9, 8}); e.release();
        CHECK(e.item()->points[2].x == 9 && e.item()->points[2].y == 8);
        e.press({3, 0}, r); e.drag({3, -2}); e.release();
        CHECK(e.item()->points.size() == 5 && e.item()->points[1].y == -2 && e.point() == 1);
        CHECK(e.erasePoint() && e.item()->points.size() == 4);
        e.press({0, 0}, r); e.drag({20, 7}); e.release();       // se cruzaría: no llega hasta ahí
        CHECK(!art::crossesItself(e.item()->points));
        const auto was = e.item()->points;
        e.press({4, 4}, r); e.drag({5, 4}); e.drag({6, 4}); e.release();
        CHECK(std::fabs(e.item()->points[0].x - was[0].x - 2) < 1e-9);
        CHECK(e.undo() && e.item()->points[0].x == was[0].x && e.redo() && std::fabs(e.item()->points[0].x - was[0].x - 2) < 1e-9);
        // Orden, copia y borrado; deshacerlo todo deja el principio
        e.choose(0);
        CHECK(e.raise(true) && e.chosen() == 1 && !e.raise(true));
        e.duplicate();
        CHECK(e.land().items.size() == 5 && e.eraseItem() && e.land().items.size() == 4 && e.chosen() == -1);
        for (int k = 0; k < 5; ++k) e.change("base", [&](art::Terrain& t) { t.color = {uint8_t(k), 0, 0}; t.tinted = true; });
        CHECK(e.undo() && !e.land().tinted);
        while (e.undo()) {}
        CHECK(e.land().items.empty() && e.canRedo());
        while (e.redo()) {}
        CHECK(e.land().items.size() == 4 && e.land().tinted);
        // Uso al azar: nunca queda un borde cruzado ni un terreno que no se pueda leer
        uint32_t seed = 7;
        const auto rnd = [&](int n) { seed = seed * 1664525u + 1013904223u; return int((seed >> 8) % uint32_t(n)); };
        comic::LandEdit f;
        for (int k = 0; k < 4000; ++k) {
            const art::Point2 p{rnd(400) / 10.0 - 20, rnd(400) / 10.0 - 20};
            switch (rnd(16)) {
            case 0: case 1: case 2: case 3: case 4: f.press(p, 0.6); f.release(); break;
            case 5: f.press(p, 0.6); f.press(p, 0.6, true); f.release(); break;
            case 6: case 7: case 8: f.press(p, 0.6); f.drag({p.x + rnd(9) - 4, p.y + rnd(9) - 4}); f.drag({p.x + rnd(19) - 9, p.y + rnd(19) - 9}); f.release(); break;
            case 9: f.setTool(Tool(rnd(5))); break;
            case 10: f.finish(); break;
            case 11: rnd(2) ? f.undo() : f.redo(); break;
            case 12: rnd(3) ? f.erasePoint() : f.eraseItem(); break;
            case 13: f.raise(rnd(2)); if (!rnd(4)) f.duplicate(); break;
            case 14: f.choose(rnd(6) - 1); f.move(p, 0.6); f.middles(); break;
            case 15: f.change("curva", [&](art::Terrain& t) { if (f.chosen() >= 0) t.items[size_t(f.chosen())].curved ^= true; }); f.grid = rnd(3) * 0.5; break;
            }
            if (k % 50) continue;
            for (const art::LandItem& i : f.land().items) if (i.kind == art::LandItem::Kind::Zone) CHECK(!art::crossesItself(art::landOutline(i)));
            CHECK(art::Terrain::fromJson(art::Json::parse(f.land().toJson().dump())).items.size() == f.land().items.size());
            if (k % 1000 == 0) CHECK(!art::terrainNodes(f.land()).empty());
        }
        CHECK(!f.land().items.empty());
    }
    {   // Terreno en la escena: sustituye al suelo de antes y lo apoyado sigue apoyado
        const art::Library lib(std::string(ART_ROOT) + "/library");
        art::Scene s;
        lib.instantiate(s, "objects/calle-asfalto", "", {});
        const art::Id car = lib.instantiate(s, "objects/coche", "", {{}, {0, 0, 0}});
        const art::Id kennel = lib.instantiate(s, "objects/caseta", "", {{}, {0, 7.5, 0.15}});
        const art::Id cup = lib.instantiate(s, "objects/taza", "", {{}, {0, 7.5, 0.55}});
        CHECK(comic::oldGrounds(s).size() == 1);
        art::Terrain t;
        const art::Id id = comic::applyTerrain(s, t);
        const auto z = [&](art::Id i) { return std::as_const(s).find(i)->local.pos.z; };
        CHECK(comic::oldGrounds(s).empty() && comic::terrainOf(s) == id && z(car) == 0);
        CHECK(std::fabs(z(kennel)) < 0.01 && z(cup) == 0.55);
        art::LandItem road;
        road.kind = art::LandItem::Kind::Road; road.material = "asfalto"; road.width = 11; road.walk = 4; road.points = {{-30, 0}, {30, 0}};
        t.items = {road};
        CHECK(comic::applyTerrain(s, t) == id && std::fabs(z(kennel) - 0.144) < 0.012);
        // Los de la biblioteca se ponen solos en el centro, y uno por escena
        comic::Comic c = comic::Comic::create({});
        c.newScene(1, 0);
        const comic::Panel& view = c.pages[1].panels[0];
        for (const comic::ShelfItem& i : comic::shelfItems(lib)) {
            if (i.ref.rfind("objects/terreno-", 0)) continue;
            CHECK(i.section == comic::Section::Ground);
            const comic::Bench b = comic::makeBench(lib, i.ref, "tinta-color", 1);
            const art::Scene& from = b.comic.project.scenes[b.comic.pages[1].panels[0].scene];
            const art::Id put = comic::adopt(c, view.scene, view, from, b.root);
            const art::Scene& all = c.project.scenes[view.scene];
            CHECK(comic::terrainOf(all) == put && all.find(put)->local.pos.z == 0 && all.find(put)->name == i.name);
            size_t many = 0;
            for (const art::Node& n : all.nodes()) many += n.building && n.building->kind == "terreno";
            CHECK(many == 1);
        }
        const art::fs::path file = art::fs::temp_directory_path() / "terreno.comic";
        comic::save(c, file);
        const comic::Comic back = comic::load(file);
        art::fs::remove(file);
        CHECK(back.project.scenes[view.scene].nodes().size() == c.project.scenes[view.scene].nodes().size());
    }
    {   // Idiomas: mismas claves, mismos huecos (%d, %s...), toda la biblioteca, y el dibujo no cambia
        const art::Library lib(root / "library");
        const auto read = [&](const char* f) { return art::Json::parse(art::readFile(root / "library" / "i18n" / f)); };
        const art::Json en = read("en.json"), it = read("it.json");
        const auto holes = [](const std::string& s) { std::string r; for (size_t i = 0; i + 1 < s.size(); ++i) if (s[i] == '%') r += s.substr(i, std::min(s.find_first_of("sdfmYHM", i + 1), s.size()) + 1 - i); return r; };
        size_t many = 0;
        for (const auto& [key, v] : en.members()) {
            const std::string e = v.string(), i = it.string(key, "");
            const bool ok = !e.empty() && !i.empty() && holes(key) == holes(e) && holes(key) == holes(i);
            if (!ok) std::printf("traduccion: %s\n", key.c_str());
            CHECK(ok); ++many;
        }
        CHECK(many == it.members().size() && many > 2000);
        for (const comic::ShelfItem& i : comic::shelfItems(lib)) {
            const bool ok = !en.string(i.name, "").empty() && !en.string(i.group, "").empty();
            if (!ok) std::printf("sin traducir: %s / %s\n", i.group.c_str(), i.name.c_str());
            CHECK(ok);
        }
        const auto sample = [&] {
            const comic::Bench b = comic::makeBench(lib, "objects/edificio-casa-medieval", "tinta-color", 1);
            return b.comic.project.scenes[b.comic.pages[1].panels[0].scene].nodes().size();
        };
        const size_t before = sample();
        art::useLanguage(root / "library", "it");
        CHECK(art::language() == "it" && std::string(art::tr("Guardar")) == "Salva");
        CHECK(art::trName("dedo1_izq") == "dito1 sinistra" && art::trName("muro frente (planta baja)") == "muro davanti (piano terra)");
        CHECK(art::trName("Cosa mia 3") == "Cosa mia 3" && std::string(art::tr("no está")) == "no está");
        CHECK(sample() == before);
        art::useLanguage(root / "library", "es");
        CHECK(std::string(art::tr("Guardar")) == "Guardar");
        CHECK(art::pickLanguage({"fr_FR.UTF-8", "it_IT.UTF-8"}) == "it" && art::pickLanguage({"de"}) == "en" && art::pickLanguage({"es_CO.UTF-8"}) == "es");
    }
    std::printf("%d comprobaciones, %d fallos\n", checks, failures);
    return failures != 0;
} catch (const std::exception& e) { std::printf("excepcion: %s\n", e.what()); return 1; }
