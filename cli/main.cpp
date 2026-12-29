// Programa de consola: crea proyectos y los renderiza sin interfaz.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include "shelf.hpp"
#include "where.hpp"
#include "artcore/i18n.hpp"
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#endif
using namespace art;
// Argumentos en UTF-8. En Windows argv llega en la página de códigos local y
// estropearía rutas con acentos.
static std::vector<std::string> arguments(int argc, char** argv) {
#ifdef _WIN32
    (void)argc; (void)argv;
    SetConsoleOutputCP(CP_UTF8);
    std::vector<std::string> out;
    int n = 0;
    LPWSTR* w = CommandLineToArgvW(GetCommandLineW(), &n);
    for (int i = 1; w && i < n; ++i) out.push_back(pathToUtf8(fs::path(w[i])));
    LocalFree(w);
    return out;
#else
    return {argv + 1, argv + argc};
#endif
}
static int usage() {
    std::puts(tr("donart-cli - uso:\n"
              "  build  RECETA.json PROYECTO        crea un proyecto desde una receta\n"
              "  info   PROYECTO                    muestra escenas, camaras y elementos\n"
              "  list   [--library DIR]             lista la biblioteca\n"
              "  render PROYECTO SALIDA.png         dibuja una escena\n"
              "  page   PROYECTO N SALIDA.png       dibuja la pagina N (0 = portada)\n"
              "  export PROYECTO SALIDA.pdf|.cbz    exporta todas las paginas\n"
              "  thumbs CARPETA                     miniaturas de toda la biblioteca\n"
              "opciones: --library DIR  --scene N  --camera N  --style NOMBRE\n"
              "          --size ANCHOxALTO  --dpi N  --threads N\n"
              "          --vector   (export a .pdf en vectores)"));
    return 2;
}
static int integer(const std::string& s) {
    char* end = nullptr;
    const long v = std::strtol(s.c_str(), &end, 10);
    if (s.empty() || *end || v < 0 || v > 100000) throw std::invalid_argument(tr("número no válido: ") + s);
    return int(v);
}
int main(int argc, char** argv) try {
    std::vector<std::string> wanted;                 // idioma: el de la terminal o, en Windows, el del sistema
    for (const char* v : {"LANGUAGE", "LC_ALL", "LANG"}) if (const char* l = std::getenv(v); l && *l) wanted.push_back(l);
#ifdef _WIN32
    const int own = GetUserDefaultUILanguage() & 0x3ff;
    wanted.push_back(own == 0x0a ? "es" : own == 0x10 ? "it" : "en");
#endif
    useLanguage(comic::findLibrary(), pickLanguage(wanted));
    const std::vector<std::string> args = arguments(argc, argv);
    std::vector<std::string> pos;
    std::string library, style = "linea-clara";
    int scene = 0, camera = 0;
    RenderSettings rs;
    bool vector = false;
    for (size_t i = 0; i < args.size(); ++i) {
        const std::string a = args[i];
        if (a == "--vector") { vector = true; continue; }
        if (a.rfind("--", 0) != 0) { pos.push_back(a); continue; }
        if (++i >= args.size()) return usage();
        const std::string v = args[i];
        if (a == "--library") library = v;
        else if (a == "--scene") scene = integer(v);
        else if (a == "--camera") camera = integer(v);
        else if (a == "--style") style = v;
        else if (a == "--dpi") rs.dpi = integer(v);
        else if (a == "--threads") rs.threads = integer(v);
        else if (a == "--size") {
            const size_t x = v.find('x');
            if (x == std::string::npos) return usage();
            rs.width = integer(v.substr(0, x));
            rs.height = integer(v.substr(x + 1));
        } else return usage();
    }
    if (library.empty()) library = pathToUtf8(comic::findLibrary());
    const Library lib{pathFromUtf8(library)};
    const std::string cmd = pos.empty() ? "" : pos[0];
    if (cmd == "list") {
        for (const char* c : {"characters", "objects", "styles"})
            for (const std::string& n : lib.list(c)) std::puts(n.c_str());
    } else if (cmd == "build" && pos.size() == 3) {
        const Json j = Json::parse(readFile(pathFromUtf8(pos[1])));
        comic::save(comic::fromRecipe(lib, j, *comic::loadResources(pathFromUtf8(library)).fonts), pathFromUtf8(pos[2]));
    } else if (cmd == "thumbs" && pos.size() == 2) {
        fs::create_directories(pathFromUtf8(pos[1]));
        const Style st = Style::fromJson(lib.load("styles/" + style));
        for (const comic::ShelfItem& i : comic::shelfItems(lib)) {
            const auto t0 = std::chrono::steady_clock::now();
            const Image im = comic::thumbnail(comic::makeBench(lib, i.ref, style, 1), st, 192, rs.threads);
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            std::printf("%d %5.0f ms  %s / %s / %s\n", int(i.section), ms, comic::sectionName(i.section), i.group.c_str(), i.name.c_str());
            writeFile(pathFromUtf8(pos[1]) / pathFromUtf8(std::to_string(int(i.section)) + "_" + i.ref.substr(i.ref.find('/') + 1) + ".png"), pngEncode(im, 150));
        }
    } else if (cmd == "info" && pos.size() == 2) {
        const Project p = loadProject(pathFromUtf8(pos[1]));
        std::printf("titulo: %s\n", p.title.c_str());
        for (size_t i = 0; i < p.scenes.size(); ++i) {
            std::printf("escena %zu: %s, %zu elementos\n", i, p.scenes[i].name.c_str(), p.scenes[i].nodes().size());
            for (size_t c = 0; c < p.scenes[i].cameras.size(); ++c) std::printf("  camara %zu: %s\n", c, p.scenes[i].cameras[c].name.c_str());
        }
    } else if (cmd == "render" && pos.size() == 3) {
        const Project p = loadProject(pathFromUtf8(pos[1]));
        if (size_t(scene) >= p.scenes.size() || size_t(camera) >= p.scenes[size_t(scene)].cameras.size())
            throw std::invalid_argument("esa escena o cámara no existe");
        const Scene& s = p.scenes[size_t(scene)];
        const Style st = Style::fromJson(lib.load("styles/" + style));
        const auto t0 = std::chrono::steady_clock::now();
        const Image im = render(s, s.cameras[size_t(camera)], st, rs);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        writeFile(pathFromUtf8(pos[2]), pngEncode(im, rs.dpi));
        std::printf("%dx%d  %.0f ms  huella %016llx\n", im.width, im.height, ms, static_cast<unsigned long long>(im.hash()));
    } else if (cmd == "page" && pos.size() == 4) {
        comic::ComposeOptions o;
        o.dpi = rs.dpi; o.threads = rs.threads;
        comic::Comic c = comic::load(pathFromUtf8(pos[1]));
        comic::completeHair(c, lib);
        const int n = integer(pos[2]);
        if (n < 0 || size_t(n) >= c.pages.size()) throw std::runtime_error("el cómic tiene las páginas 0 a " + std::to_string(c.pages.size() - 1));
        const Image im = comic::composePage(c, size_t(n), comic::loadResources(pathFromUtf8(library)), o);
        writeFile(pathFromUtf8(pos[3]), pngEncode(im, rs.dpi));
    } else if (cmd == "export" && pos.size() == 3) {
        comic::Comic c = comic::load(pathFromUtf8(pos[1]));
        comic::completeHair(c, lib);
        const fs::path out = pathFromUtf8(pos[2]);
        const comic::Resources st = comic::loadResources(pathFromUtf8(library));
        if (out.extension() == ".pdf" && vector) {
            int raster = 0;
            comic::exportVectorPdf(c, st, out, true, {}, &raster);
            std::printf("paneles exportados como imagen: %d\n", raster);
        } else if (out.extension() == ".pdf") comic::exportPdf(c, st, out, rs.dpi, true);
        else if (out.extension() == ".cbz") comic::exportCbz(c, st, out, rs.dpi);
        else throw std::invalid_argument("formatos admitidos: .pdf y .cbz");
    } else return usage();
    return 0;
} catch (const std::exception& e) {
    std::fprintf(stderr, "error: %s\n", e.what());
    return 1;
}
