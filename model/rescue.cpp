#include "rescue.hpp"
#include <algorithm>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <signal.h>
#include <unistd.h>
#endif
namespace comic {
namespace {
long myPid() {
#ifdef _WIN32
    return long(GetCurrentProcessId());
#else
    return long(getpid());
#endif
}
// Si ese proceso sigue abierto y es este mismo programa: el sistema reutiliza los números,
// y con mirar solo el número otro programa cualquiera escondería la copia.
bool running(long pid) {
    if (pid <= 0) return false;
#ifdef _WIN32
    const HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, DWORD(pid));
    if (!h) return GetLastError() == ERROR_ACCESS_DENIED;
    DWORD code = 0;
    bool alive = GetExitCodeProcess(h, &code) && code == STILL_ACTIVE;
    if (alive) {
        const auto name = [](HANDLE p) {
            wchar_t path[1024];
            DWORD n = 1024;
            return QueryFullProcessImageNameW(p, 0, path, &n) ? art::fs::path(std::wstring(path, n)).filename().wstring() : std::wstring();
        };
        const std::wstring other = name(h);
        alive = other.empty() || lstrcmpiW(other.c_str(), name(GetCurrentProcess()).c_str()) == 0;
    }
    CloseHandle(h);
    return alive;
#else
    if (kill(pid_t(pid), 0) != 0 && errno != EPERM) return false;
    std::error_code none, e;
    if (!art::fs::exists("/proc/self/exe", none)) return true;
    const auto name = [&](const std::string& who) {
        std::string n = art::fs::read_symlink("/proc/" + who + "/exe", e).filename().string();
        const std::string gone = " (deleted)";      // el programa se ha vuelto a compilar mientras estaba abierto
        if (n.size() > gone.size() && n.compare(n.size() - gone.size(), gone.size(), gone) == 0) n.resize(n.size() - gone.size());
        return n;
    };
    const std::string other = name(std::to_string(pid));
    if (e) return e == std::errc::permission_denied;      // de otro usuario; si ya terminó, no hay nada que leer
    return other == name("self");
#endif
}
}
std::string rescueId() { return std::to_string(myPid()) + "-" + std::to_string(static_cast<long long>(std::time(nullptr))); }
void writeRescue(const art::fs::path& dir, const std::string& id, const Comic& c, const art::fs::path& original) {
    art::fs::create_directories(dir);
    // Primero con otro nombre: un corte a mitad no estropea la copia anterior.
    const art::fs::path copy = dir / (id + ".comic"), info = dir / (id + ".json"), half = dir / (id + ".tmp");
    save(c, half);
    art::fs::rename(half, copy);
    art::Json o = art::Json::object();
    o.set("original", original.empty() ? std::string() : art::pathToUtf8(art::fs::absolute(original)));
    o.set("title", c.project.title);
    o.set("time", double(std::time(nullptr)));
    art::writeFile(half, o.dump());
    art::fs::rename(half, info);
}
void dropRescue(const art::fs::path& dir, const std::string& id) {
    std::error_code e;
    for (const char* k : {".comic", ".json", ".tmp"}) art::fs::remove(dir / (id + k), e);
}
void dropRescue(const Rescue& r) { dropRescue(r.copy.parent_path(), art::pathToUtf8(r.copy.stem())); }
std::vector<Rescue> findRescues(const art::fs::path& dir, const std::string& own) {
    std::vector<Rescue> all;
    std::error_code e;
    for (const auto& f : art::fs::directory_iterator(dir, e)) {
        if (f.path().extension() != ".comic") continue;
        const std::string id = art::pathToUtf8(f.path().stem());
        if (id == own) continue;
        const long pid = std::atol(id.c_str());
        if (pid != myPid() && running(pid)) continue;
        Rescue r;
        r.copy = f.path();
        try {
            const art::Json o = art::Json::parse(art::readFile(dir / (id + ".json"), 1 << 20));
            const std::string from = o.string("original", "");
            if (!from.empty()) r.original = art::pathFromUtf8(from);
            r.title = o.string("title", "");
            r.time = std::time_t(o.number("time", 0));
        } catch (const std::exception&) {}      // sin los datos, la copia sigue sirviendo
        all.push_back(std::move(r));
    }
    std::sort(all.begin(), all.end(), [](const Rescue& a, const Rescue& b) { return a.time != b.time ? a.time > b.time : a.copy < b.copy; });
    return all;
}
}
