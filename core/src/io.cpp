#include "artcore/i18n.hpp"
#include "artcore/io.hpp"
#include <zlib.h>
#include <fstream>
#include <stdexcept>
namespace art {
namespace {
[[noreturn]] void fail(const std::string& s) { throw std::runtime_error(s); }
void le(std::string& o, uint32_t v, int n) { for (int i = 0; i < n; ++i) o += char(v >> (8 * i)); }
void be32(std::string& o, uint32_t v) { for (int i = 3; i >= 0; --i) o += char(v >> (8 * i)); }
uint32_t rd(std::string_view s, size_t at, int n) {
    if (at > s.size() || s.size() - at < size_t(n)) fail(tr("ZIP dañado o incompleto"));
    uint32_t v = 0;
    for (int i = 0; i < n; ++i) v |= uint32_t(uint8_t(s[at + size_t(i)])) << (8 * i);
    return v;
}
uint32_t crc(std::string_view d) { return uint32_t(crc32(crc32(0, nullptr, 0), reinterpret_cast<const Bytef*>(d.data()), uInt(d.size()))); }
std::string deflateAll(std::string_view in, int windowBits) {
    if (in.size() > 0xFFFFFFFFu) fail(tr("datos demasiado grandes"));
    z_stream z{};
    if (deflateInit2(&z, 6, Z_DEFLATED, windowBits, 8, Z_DEFAULT_STRATEGY) != Z_OK) fail(tr("zlib no disponible"));
    std::string out(deflateBound(&z, uLong(in.size())), '\0');
    z.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(in.data()));
    z.avail_in = uInt(in.size());
    z.next_out = reinterpret_cast<Bytef*>(out.data());
    z.avail_out = uInt(out.size());
    const int r = deflate(&z, Z_FINISH);
    out.resize(z.total_out);
    deflateEnd(&z);
    if (r != Z_STREAM_END) fail(tr("error al comprimir"));
    return out;
}
std::string inflateRaw(std::string_view in, size_t size) {
    std::string out(size, '\0');
    char spare;
    z_stream z{};
    if (inflateInit2(&z, -15) != Z_OK) fail(tr("zlib no disponible"));
    z.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(in.data()));
    z.avail_in = uInt(in.size());
    z.next_out = reinterpret_cast<Bytef*>(size ? out.data() : &spare);
    z.avail_out = uInt(size ? size : 1);
    const int r = inflate(&z, Z_FINISH);
    const size_t got = z.total_out;
    inflateEnd(&z);
    if (r != Z_STREAM_END || got != size) fail(tr("ZIP dañado: tamaño incorrecto"));
    return out;
}
}  // namespace

fs::path pathFromUtf8(const std::string& s) {
#if __cplusplus >= 202002L
    return fs::path(std::u8string(s.begin(), s.end()));
#else
    return fs::u8path(s);
#endif
}
std::string pathToUtf8(const fs::path& p) {
    const auto s = p.u8string();
    return std::string(s.begin(), s.end());
}
uint64_t Image::hash() const {
    uint64_t h = 1469598103934665603ull;  // FNV-1a
    for (const uint8_t b : rgb) h = (h ^ b) * 1099511628211ull;
    return h;
}
std::string readFile(const fs::path& p, size_t maxBytes) {
    std::ifstream f(p, std::ios::binary | std::ios::ate);
    if (!f) fail(tr("no se puede abrir ") + pathToUtf8(p));
    const auto n = f.tellg();
    if (n < 0 || size_t(n) > maxBytes) fail(tr("archivo demasiado grande: ") + pathToUtf8(p));
    std::string s(size_t(n), '\0');
    f.seekg(0);
    if (!f.read(s.data(), n)) fail(tr("error al leer ") + pathToUtf8(p));
    return s;
}
void writeFile(const fs::path& p, std::string_view data) {
    fs::path tmp = p;
    tmp += ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        f.write(data.data(), std::streamsize(data.size()));
        f.close();
        if (!f) fail(tr("no se puede escribir ") + pathToUtf8(p));
    }
    fs::rename(tmp, p);
}

std::string zipWrite(const std::vector<ZipEntry>& es, bool compress) {
    if (es.size() > 0xFFFF) fail(tr("demasiadas entradas en el ZIP"));
    std::string out, dir;
    for (const ZipEntry& e : es) {
        std::string packed = compress ? deflateAll(e.data, -15) : std::string();
        const bool store = !compress || packed.size() >= e.data.size();
        const std::string& body = store ? e.data : packed;
        if (e.name.size() > 0xFFFF || out.size() + body.size() > 0xFFFFFFFFu - 0x20000u) fail(tr("ZIP demasiado grande"));
        std::string h;
        le(h, 20, 2); le(h, 0x0800, 2);  // nombres en UTF-8
        le(h, store ? 0 : 8, 2);
        le(h, 0, 2); le(h, 0x0021, 2);   // fecha fija (1980-01-01): mismo proyecto, mismos bytes
        le(h, crc(e.data), 4);
        le(h, uint32_t(body.size()), 4); le(h, uint32_t(e.data.size()), 4);
        le(h, uint32_t(e.name.size()), 2); le(h, 0, 2);
        const uint32_t at = uint32_t(out.size());
        le(out, 0x04034b50, 4); out += h; out += e.name; out += body;
        le(dir, 0x02014b50, 4); le(dir, 20, 2); dir += h;
        le(dir, 0, 2); le(dir, 0, 2); le(dir, 0, 2); le(dir, 0, 4); le(dir, at, 4);
        dir += e.name;
    }
    const uint32_t at = uint32_t(out.size());
    out += dir;
    le(out, 0x06054b50, 4); le(out, 0, 4);
    le(out, uint32_t(es.size()), 2); le(out, uint32_t(es.size()), 2);
    le(out, uint32_t(dir.size()), 4); le(out, at, 4); le(out, 0, 2);
    return out;
}
std::vector<ZipEntry> zipRead(std::string_view z, size_t maxTotal) {
    if (z.size() < 22) fail(tr("no es un archivo ZIP"));
    size_t e = z.size() - 22;
    while (rd(z, e, 4) != 0x06054b50) {
        if (e == 0 || z.size() - e > 22 + 0xFFFF) fail(tr("no es un archivo ZIP"));
        --e;
    }
    const uint32_t n = rd(z, e + 10, 2);
    size_t p = rd(z, e + 16, 4), total = 0;
    std::vector<ZipEntry> out;
    for (uint32_t i = 0; i < n; ++i) {
        if (rd(z, p, 4) != 0x02014b50) fail(tr("ZIP dañado: índice"));
        const uint32_t flags = rd(z, p + 8, 2), method = rd(z, p + 10, 2), sum = rd(z, p + 16, 4),
                       packed = rd(z, p + 20, 4), size = rd(z, p + 24, 4), nl = rd(z, p + 28, 2),
                       skip = rd(z, p + 30, 2) + rd(z, p + 32, 2);
        const size_t at = rd(z, p + 42, 4);
        if (flags & 1) fail(tr("ZIP cifrado: no admitido"));
        if (p + 46 + nl > z.size()) fail(tr("ZIP dañado o incompleto"));
        ZipEntry en;
        en.name = z.substr(p + 46, nl);
        if (rd(z, at, 4) != 0x04034b50) fail(tr("ZIP dañado: cabecera"));
        const size_t body = at + 30 + rd(z, at + 26, 2) + rd(z, at + 28, 2);
        if (body > z.size() || z.size() - body < packed) fail(tr("ZIP dañado o incompleto"));
        // El límite se comprueba antes de reservar memoria.
        if (size > maxTotal - total) fail(tr("el contenido del ZIP es demasiado grande"));
        total += size;
        const std::string_view src = z.substr(body, packed);
        if (method == 0 && packed == size) en.data = src;
        else if (method == 8) en.data = inflateRaw(src, size);
        else fail(tr("ZIP con compresión no admitida"));
        if (crc(en.data) != sum) fail(tr("ZIP dañado: suma de control"));
        out.push_back(std::move(en));
        p += 46 + nl + skip;
    }
    return out;
}

std::string zlibCompress(std::string_view d) { return deflateAll(d, 15); }
std::string pngRows(const Image& im) {
    const size_t row = size_t(im.width) * 3;
    std::string raw;
    raw.reserve((row + 1) * size_t(im.height));
    for (int y = 0; y < im.height; ++y) {
        const uint8_t* s = im.rgb.data() + row * size_t(y);
        raw += '\1';  // filtro Sub
        for (size_t x = 0; x < row; ++x) raw += char(s[x] - (x >= 3 ? s[x - 3] : 0));
    }
    return deflateAll(raw, 15);
}
std::string pngEncode(const Image& im, double dpi) {
    std::string out("\x89PNG\r\n\x1a\n", 8);
    const auto chunk = [&](const char* type, const std::string& d) {
        be32(out, uint32_t(d.size()));
        const std::string body = type + d;
        out += body;
        be32(out, crc(body));
    };
    std::string h;
    be32(h, uint32_t(im.width)); be32(h, uint32_t(im.height));
    h += std::string("\x08\x02\x00\x00\x00", 5);
    chunk("IHDR", h);
    std::string d;
    const uint32_t ppm = uint32_t(dpi / 0.0254 + 0.5);
    be32(d, ppm); be32(d, ppm); d += '\1';
    chunk("pHYs", d);
    chunk("IDAT", pngRows(im));
    chunk("IEND", "");
    return out;
}
}  // namespace art
