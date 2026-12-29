#include "artcore/i18n.hpp"
#include "artcore/font.hpp"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <mutex>
#include <stdexcept>
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H
namespace art {
namespace {
// Una sola biblioteca y un solo cerrojo: FreeType no admite hilos por sí mismo.
struct FreeType {
    FT_Library lib = nullptr;
    std::recursive_mutex lock;
    FreeType() { if (FT_Init_FreeType(&lib)) throw std::runtime_error(tr("no se puede iniciar FreeType")); }
};
FreeType& ft() { static FreeType* f = new FreeType; return *f; }
struct Pen {
    std::vector<Polyline>* out;
    double k;
    Point at(const FT_Vector* v) const { return {double(v->x) * k, -double(v->y) * k}; }
    static Pen& of(void* p) { return *static_cast<Pen*>(p); }
};
constexpr int kSteps = 8;  // tramos por curva: error < 0,1 % del cuerpo de letra
int moveTo(const FT_Vector* a, void* p) { Pen& q = Pen::of(p); q.out->push_back({q.at(a)}); return 0; }
int lineTo(const FT_Vector* a, void* p) { Pen& q = Pen::of(p); q.out->back().push_back(q.at(a)); return 0; }
int quadTo(const FT_Vector* b, const FT_Vector* c, void* p) {
    Pen& q = Pen::of(p);
    const Point s = q.out->back().back(), m = q.at(b), e = q.at(c);
    for (int i = 1; i <= kSteps; ++i) {
        const double t = double(i) / kSteps, u = 1 - t;
        q.out->back().push_back({u * u * s.x + 2 * u * t * m.x + t * t * e.x, u * u * s.y + 2 * u * t * m.y + t * t * e.y});
    }
    return 0;
}
int cubicTo(const FT_Vector* b, const FT_Vector* c, const FT_Vector* d, void* p) {
    Pen& q = Pen::of(p);
    const Point s = q.out->back().back(), m = q.at(b), n = q.at(c), e = q.at(d);
    for (int i = 1; i <= kSteps; ++i) {
        const double t = double(i) / kSteps, u = 1 - t, a0 = u * u * u, a1 = 3 * u * u * t, a2 = 3 * u * t * t, a3 = t * t * t;
        q.out->back().push_back({a0 * s.x + a1 * m.x + a2 * n.x + a3 * e.x, a0 * s.y + a1 * m.y + a2 * n.y + a3 * e.y});
    }
    return 0;
}
}  // namespace
struct Font::Impl {
    std::string data;
    FT_Face face = nullptr;
    double k = 0;
    std::map<char32_t, Glyph> cache;
};
Font::Font() : impl_(std::make_unique<Impl>()) {}
Font::~Font() {
    const std::lock_guard<std::recursive_mutex> g(ft().lock);
    if (impl_->face) FT_Done_Face(impl_->face);
}
const Font::Glyph& Font::glyph(char32_t c) const {
    const std::lock_guard<std::recursive_mutex> g(ft().lock);
    const auto it = impl_->cache.find(c);
    if (it != impl_->cache.end()) return it->second;  // las referencias de std::map no caducan
    Glyph out;
    if (!FT_Load_Glyph(impl_->face, FT_Get_Char_Index(impl_->face, c), FT_LOAD_NO_SCALE | FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP)) {
        const FT_GlyphSlot s = impl_->face->glyph;
        out.advance = double(s->metrics.horiAdvance) * impl_->k;
        if (s->format == FT_GLYPH_FORMAT_OUTLINE) {
            FT_Outline_Funcs f{};
            f.move_to = moveTo; f.line_to = lineTo; f.conic_to = quadTo; f.cubic_to = cubicTo;
            Pen pen{&out.outline, impl_->k};
            if (FT_Outline_Decompose(&s->outline, &f, &pen)) out.outline.clear();
        }
    }
    return impl_->cache.emplace(c, std::move(out)).first->second;
}
double Font::kerning(char32_t a, char32_t b) const {
    const std::lock_guard<std::recursive_mutex> g(ft().lock);
    if (!FT_HAS_KERNING(impl_->face)) return 0;
    FT_Vector v{};
    FT_Get_Kerning(impl_->face, FT_Get_Char_Index(impl_->face, a), FT_Get_Char_Index(impl_->face, b), FT_KERNING_UNSCALED, &v);
    return double(v.x) * impl_->k;
}

struct FontBook::Impl {
    std::map<std::string, fs::path> files;
    mutable std::map<std::string, std::shared_ptr<const Font>> open;
};
FontBook::FontBook() : impl_(std::make_unique<Impl>()) {}
FontBook::~FontBook() = default;
int FontBook::addFolder(const fs::path& dir) {
    int n = 0;
    std::error_code ec;
    std::vector<fs::path> files;
    for (fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
        std::string e = pathToUtf8(it->path().extension());
        std::transform(e.begin(), e.end(), e.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? char(c + 32) : c; });
        if (e == ".ttf" || e == ".otf") files.push_back(it->path());
    }
    std::sort(files.begin(), files.end());
    for (const fs::path& f : files) {
        try {
            const std::string data = readFile(f, size_t(64) << 20);
            const std::lock_guard<std::recursive_mutex> g(ft().lock);
            FT_Face face = nullptr;
            if (FT_New_Memory_Face(ft().lib, reinterpret_cast<const FT_Byte*>(data.data()), FT_Long(data.size()), 0, &face)) continue;
            if (FT_IS_SCALABLE(face) && face->family_name) {
                std::string name = face->family_name;
                if (face->style_name && std::string(face->style_name) != "Regular") name += std::string(" ") + face->style_name;
                n += impl_->files.emplace(name, f).second;
            }
            FT_Done_Face(face);
        } catch (const std::exception&) {}  // un archivo ilegible no impide usar los demás
    }
    return n;
}
int FontBook::addSystem() {
    int n = 0;
#ifdef _WIN32
    if (const wchar_t* w = _wgetenv(L"SystemRoot")) n += addFolder(fs::path(w) / "Fonts");
    if (const wchar_t* w = _wgetenv(L"LOCALAPPDATA")) n += addFolder(fs::path(w) / "Microsoft" / "Windows" / "Fonts");
#else
    n += addFolder("/usr/share/fonts") + addFolder("/usr/local/share/fonts");
    if (const char* h = std::getenv("HOME")) n += addFolder(fs::path(h) / ".local/share/fonts") + addFolder(fs::path(h) / ".fonts");
#endif
    return n;
}
std::vector<std::string> FontBook::names() const {
    const std::lock_guard<std::recursive_mutex> g(ft().lock);
    std::vector<std::string> v;
    for (const auto& f : impl_->files) v.push_back(f.first);
    return v;
}
bool FontBook::has(const std::string& name) const {
    const std::lock_guard<std::recursive_mutex> g(ft().lock);
    return impl_->files.count(name) != 0;
}
std::shared_ptr<const Font> FontBook::get(const std::string& wanted) const {
    const std::lock_guard<std::recursive_mutex> g(ft().lock);
    auto f = impl_->files.find(wanted);
    if (f == impl_->files.end()) f = impl_->files.find("Comic Neue Bold");
    if (f == impl_->files.end()) f = impl_->files.begin();
    if (f == impl_->files.end()) throw std::runtime_error(tr("no hay ninguna fuente disponible"));
    auto& slot = impl_->open[f->first];
    if (slot) return slot;
    const std::shared_ptr<Font> font(new Font);
    font->impl_->data = readFile(f->second, size_t(64) << 20);
    const std::string& d = font->impl_->data;
    if (FT_New_Memory_Face(ft().lib, reinterpret_cast<const FT_Byte*>(d.data()), FT_Long(d.size()), 0, &font->impl_->face))
        throw std::runtime_error(tr("no se puede leer la fuente ") + f->first);
    const FT_Face face = font->impl_->face;
    const double k = font->impl_->k = 1.0 / face->units_per_EM;
    font->ascent_ = face->ascender * k;
    font->descent_ = -face->descender * k;
    font->height_ = face->height * k;
    return slot = font;
}

std::u32string decodeUtf8(const std::string& s) {
    std::u32string out;
    for (size_t i = 0; i < s.size();) {
        const auto c = static_cast<unsigned char>(s[i++]);
        const int more = c < 0x80 ? 0 : c >= 0xF0 && c < 0xF5 ? 3 : c >= 0xE0 && c < 0xF0 ? 2 : c >= 0xC2 && c < 0xE0 ? 1 : -1;
        if (more < 0) { out += U'\uFFFD'; continue; }
        char32_t u = more ? c & (0x3Fu >> more) : c;
        bool ok = true;
        for (int k = 0; k < more && ok; ++k) {
            if (i < s.size() && (static_cast<unsigned char>(s[i]) & 0xC0) == 0x80) u = u << 6 | (static_cast<unsigned char>(s[i++]) & 0x3Fu);
            else ok = false;
        }
        out += ok ? u : U'\uFFFD';
    }
    return out;
}
TextLayout layoutText(const Font& f, const std::string& utf8, double size, double width, int align, double spacing) {
    const std::u32string t = decodeUtf8(utf8);
    const auto measure = [&](size_t a, size_t b) {
        double w = 0;
        for (size_t i = a; i < b; ++i) w += (f.glyph(t[i]).advance + (i + 1 < b ? f.kerning(t[i], t[i + 1]) : 0)) * size;
        return w;
    };
    std::vector<std::pair<size_t, size_t>> lines;
    for (size_t a = 0; a <= t.size();) {
        size_t end = t.find(U'\n', a);
        if (end == std::u32string::npos) end = t.size();
        while (true) {
            // Se corta en el último espacio que cabe; una palabra enorme, por letras.
            size_t cut = end;
            if (width > 0 && measure(a, end) > width) {
                size_t fit = a, space = a;
                double w = 0;
                for (size_t i = a; i < end; ++i) {
                    w += f.glyph(t[i]).advance * size;
                    if (t[i] == U' ') space = i;
                    if (w > width && t[i] != U' ') break;
                    fit = i + 1;
                }
                cut = fit >= end ? end : space > a ? space : std::max(fit, a + 1);
            }
            size_t b = cut;
            while (b > a && t[b - 1] == U' ') --b;
            lines.push_back({a, b});
            a = cut;
            if (a >= end) break;
            while (a < end && t[a] == U' ') ++a;
        }
        a = end + 1;
    }
    TextLayout out;
    out.lines = int(lines.size());
    for (const auto& [a, b] : lines) out.width = std::max(out.width, measure(a, b));
    const double box = width > 0 ? width : out.width, step = f.lineHeight() * size * spacing;
    double y = f.ascent() * size;
    for (const auto& [a, b] : lines) {
        double x = (box - measure(a, b)) * (align == 1 ? 0.5 : align == 2 ? 1.0 : 0.0);
        for (size_t i = a; i < b; ++i) {
            const Font::Glyph& g = f.glyph(t[i]);
            for (const Polyline& p : g.outline) {
                out.outline.emplace_back();
                for (const Point& q : p) out.outline.back().push_back({x + q.x * size, y + q.y * size});
            }
            x += (g.advance + (i + 1 < b ? f.kerning(t[i], t[i + 1]) : 0)) * size;
        }
        y += step;
    }
    out.height = (f.ascent() + f.descent()) * size + step * double(lines.size() - 1);
    return out;
}
}  // namespace art
