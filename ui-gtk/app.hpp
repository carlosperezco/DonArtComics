// Nombre del programa y carpetas del usuario, en un solo sitio.
#pragma once
#include <gtk/gtk.h>
#include "artcore/i18n.hpp"
#include "artcore/io.hpp"
#include "where.hpp"
using art::tr;
using art::trName;
#ifndef DONART_VERSION
#define DONART_VERSION "0.9.0"
#endif
constexpr const char* kAppName = "DonArt Comics Maker";
constexpr const char* kAppId = "com.donatellatech.DonArtComicsMaker";
constexpr const char* kAppDir = "donart-comics-maker";       // carpetas del usuario, icono y ejecutable
constexpr const char* kAppSite = "https://donatellatech.com/DonArtComics";
constexpr const char* kAppMail = "contacto@donatellatech.com";
inline art::fs::path userLibrary() { return art::pathFromUtf8(g_get_user_data_dir()) / kAppDir; }
inline art::fs::path rescueDir() { return userLibrary() / "rescate"; }
inline art::fs::path settingsFile() { return art::pathFromUtf8(g_get_user_config_dir()) / kAppDir / "settings.json"; }
inline art::fs::path languageFile() { return settingsFile().parent_path() / "language"; }      // vacío: el del sistema
inline std::string chosenLanguage() {
    std::error_code e;
    return art::fs::exists(languageFile(), e) ? art::readFile(languageFile(), 100) : "";
}
inline void applyLanguage(const std::string& code) {
    static const std::vector<std::string> system = [] {          // antes de cambiar LANGUAGE
        std::vector<std::string> v;
        for (const char* const* l = g_get_language_names(); *l; ++l) v.push_back(*l);
        return v;
    }();
    art::useLanguage(comic::findLibrary(), code.empty() ? art::pickLanguage(system) : code);
    g_setenv("LANGUAGE", art::language().c_str(), TRUE);         // los textos propios de GTK
}
// Antes de la 0.9 el programa se llamaba comicsmaker: la primera vez se copia lo que el usuario guardó allí.
inline void bringOldData() {
    for (const char* base : {g_get_user_data_dir(), g_get_user_config_dir()}) {
        const art::fs::path from = art::pathFromUtf8(base) / "comicsmaker", to = art::pathFromUtf8(base) / kAppDir;
        std::error_code e;
        if (!art::fs::is_directory(from, e) || art::fs::exists(to, e)) continue;
        // Con otro nombre hasta terminar: si se corta a medias, la próxima vez empieza de nuevo.
        const art::fs::path half = art::pathFromUtf8(base) / (std::string(kAppDir) + ".copiando");
        art::fs::remove_all(half, e);
        e.clear();
        art::fs::copy(from, half, art::fs::copy_options::recursive, e);
        if (!e) art::fs::rename(half, to, e);
        if (e) g_warning("no se pudo copiar la biblioteca anterior: %s", e.message().c_str());
    }
}
