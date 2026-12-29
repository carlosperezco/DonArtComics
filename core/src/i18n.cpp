#include "artcore/i18n.hpp"
#include <atomic>
#include <memory>
#include <map>
#include <unordered_map>
#include "artcore/json.hpp"
namespace art {
namespace {
std::string code_ = "es";
using Words = std::unordered_map<std::string, std::string>;
// Al cambiar de idioma, el diccionario anterior sigue existiendo: otro hilo puede estar leyéndolo, y lo
// que devolvió tr() sigue valiendo.
const Words& none() { static const Words w; return w; }
std::atomic<const Words*> now_{nullptr};
const Words& words() { const Words* w = now_.load(std::memory_order_acquire); return w ? *w : none(); }
}
const char* tr(const char* t) {
    if (words().empty()) return t;
    const auto it = words().find(t);
    return it == words().end() ? t : it->second.c_str();
}
std::string tr(const std::string& t) {
    const auto it = words().find(t);
    return it == words().end() ? t : it->second;
}
std::string trName(const std::string& t) {
    if (words().empty() || t.empty()) return t;
    if (const auto it = words().find(t); it != words().end()) return it->second;
    if (t[0] >= 'A' && t[0] <= 'Z') {                 // «Cuadro 2», «Casa 3»: solo se separa el número
        const size_t end = t.find_last_not_of("0123456789 ") + 1;
        return end == t.size() || !end ? t : tr(t.substr(0, end)) + t.substr(end);
    }
    // Las piezas («ventana frente ala derecha 2», «mano_der»), palabra a palabra, y solo si se conocen todas.
    std::string out;
    for (size_t i = 0; i < t.size();) {
        const size_t gap = t.find_first_not_of(" _-.()0123456789", i);
        if (gap != i) { for (size_t k = i; k < std::min(gap, t.size()); ++k) out += t[k] == '_' ? ' ' : t[k]; i = gap; if (gap == std::string::npos) break; }
        size_t end = std::min(t.find_first_of("()", i), t.size());        // «(planta baja)» va entero
        if (!words().count(t.substr(i, end - i))) end = std::min(t.find_first_of(" _-.()0123456789", i), t.size());
        const std::string w = t.substr(i, end - i);
        const bool own = w.size() < 2 ? !words().count(w) : (w[0] >= 'A' && w[0] <= 'Z') || w == "·";   // letras sueltas y nombres propios
        if (!own || words().count(w)) {
            const auto it = words().find(w);
            if (it == words().end()) return t;
            if (it->second != "-") out += it->second; else if (!out.empty() && out.back() == ' ') out.pop_back();   // «de», «del»: sobran en inglés
        } else out += w;
        i = end;
    }
    return out;
}
const std::vector<Language>& languages() { static const std::vector<Language> l = {{"es", "Español"}, {"en", "English"}, {"it", "Italiano"}}; return l; }
const std::string& language() { return code_; }
void useLanguage(const fs::path& library, const std::string& code) {
    static std::map<std::string, std::unique_ptr<const Words>> read;        // cada idioma se lee una vez
    if (const auto it = read.find(code); it != read.end()) { code_ = code; now_.store(it->second.get(), std::memory_order_release); return; }
    now_.store(nullptr, std::memory_order_release);
    code_ = "es";
    std::error_code e;
    const fs::path f = library / "i18n" / (code + ".json");
    bool known = false;
    for (const Language& l : languages()) known |= code == l.code;
    if (!known || code == "es" || !fs::is_regular_file(f, e)) return;
    const Json j = Json::parse(readFile(f));
    auto w = std::make_unique<Words>();
    for (const auto& [k, v] : j.members()) (*w)[k] = v.string();
    code_ = code;
    now_.store((read[code] = std::move(w)).get(), std::memory_order_release);
}
std::string pickLanguage(const std::vector<std::string>& wanted) {
    for (const std::string& w : wanted) for (const Language& l : languages()) if (w.compare(0, 2, l.code) == 0 && (w.size() == 2 || w[2] == '_' || w[2] == '-' || w[2] == '.')) return l.code;
    return "en";
}
}
