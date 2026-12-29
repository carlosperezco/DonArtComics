#include "window.hpp"
#include "where.hpp"
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
static Window* create(GtkApplication* app) {
    try { return new Window(app, comic::findLibrary()); }
    catch (const std::exception& e) { g_printerr("%s: %s\n", kAppName, e.what()); return nullptr; }
}
#ifdef _WIN32
// Si el programa falla, deja anotado dónde: «fallo.txt», junto a las copias de rescate.
static wchar_t crashFile[1024];
static LONG WINAPI onCrash(EXCEPTION_POINTERS* e) {
    HMODULE m = nullptr;
    wchar_t name[MAX_PATH] = L"?";
    char line[1200];
    const void* at = e->ExceptionRecord->ExceptionAddress;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, static_cast<LPCWSTR>(at), &m)) GetModuleFileNameW(m, name, MAX_PATH);
    const int n = wsprintfA(line, "fallo 0x%08lx en %ls + 0x%lx\r\n", e->ExceptionRecord->ExceptionCode, name, static_cast<unsigned long>(static_cast<const char*>(at) - reinterpret_cast<const char*>(m)));
    const HANDLE f = CreateFileW(crashFile, FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f != INVALID_HANDLE_VALUE) { DWORD done = 0; WriteFile(f, line, DWORD(n), &done, nullptr); CloseHandle(f); }
    return EXCEPTION_CONTINUE_SEARCH;
}
#endif
int main(int argc, char** argv) {
    g_set_application_name(kAppName);
    bringOldData();
    try {
        applyLanguage(chosenLanguage());
    } catch (const std::exception& e) { g_printerr("%s: %s\n", kAppName, e.what()); }
#ifdef _WIN32
    // GTK 4.24.1 y anteriores: al destruir un campo de texto, el teclado de Windows (IME) puede quedar
    // apuntando a memoria liberada y cerrar el programa. Hasta la 4.24.2 se usa el teclado propio de GTK.
    if (gtk_check_version(4, 24, 2) && !g_getenv("GTK_IM_MODULE")) g_setenv("GTK_IM_MODULE", "gtk-im-context-simple", FALSE);
    try {
        art::fs::create_directories(rescueDir());
        const std::wstring w = (rescueDir() / "fallo.txt").wstring();
        if (w.size() < 1024) { std::copy(w.begin(), w.end(), crashFile); SetUnhandledExceptionFilter(onCrash); }
    } catch (const std::exception&) {}
#endif
    GtkApplication* app = gtk_application_new(kAppId, GApplicationFlags(G_APPLICATION_HANDLES_OPEN | G_APPLICATION_NON_UNIQUE));
    g_signal_connect(app, "activate", G_CALLBACK(+[](GtkApplication* a, gpointer) { if (Window* w = create(a)) w->present(); }), nullptr);
    g_signal_connect(app, "open", G_CALLBACK(+[](GtkApplication* a, GFile** f, int, const char*, gpointer) {
        Window* w = create(a);
        if (!w) return;
        if (char* p = g_file_get_path(f[0])) { w->open(art::pathFromUtf8(p)); g_free(p); }
        w->present();
    }), nullptr);
    const int r = g_application_run(G_APPLICATION(app), argc, argv);
    g_object_unref(app);
    return r;
}
