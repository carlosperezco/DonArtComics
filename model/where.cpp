#include "artcore/i18n.hpp"
#include "where.hpp"
#include <stdexcept>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
using art::tr;
namespace comic {
art::fs::path findLibrary() {
    art::fs::path exe;
#ifdef _WIN32
    static wchar_t b[32768];
    const DWORD n = GetModuleFileNameW(nullptr, b, 32768);
    exe = std::wstring(b, n);
#else
    std::error_code e;
    exe = art::fs::read_symlink("/proc/self/exe", e);
#endif
    const art::fs::path dir = exe.parent_path();
    for (const art::fs::path& p : {dir / "library", dir.parent_path() / "library", dir.parent_path() / "share" / "donart-comics-maker" / "library", art::fs::path("library")}) {
        std::error_code ec;
        if (art::fs::is_directory(p / "styles", ec)) return p;
    }
    throw std::runtime_error(tr("no se encuentra la carpeta library"));
}
}
