#include "artcore/i18n.hpp"
#include "artcore/bitmap.hpp"
#include <csetjmp>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <png.h>
extern "C" {
#include <jpeglib.h>
}
namespace art {
namespace {
constexpr uint64_t kMaxPixels = 100000000;  // 400 MB en memoria
void checkSize(uint64_t w, uint64_t h) {
    if (!w || !h || w * h > kMaxPixels) throw std::runtime_error(tr("la imagen es demasiado grande (máximo 100 megapíxeles)"));
}
Bitmap readPng(const std::string& d) {
    png_image im{};
    im.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_memory(&im, d.data(), d.size())) throw std::runtime_error(std::string(tr("PNG no válido: ")) + im.message);
    if (uint64_t(im.width) * im.height > kMaxPixels || !im.width || !im.height) { png_image_free(&im); checkSize(im.width, im.height); }
    im.format = PNG_FORMAT_RGBA;
    Bitmap b;
    b.width = int(im.width); b.height = int(im.height);
    b.rgba.resize(PNG_IMAGE_SIZE(im));
    if (!png_image_finish_read(&im, nullptr, b.rgba.data(), 0, nullptr)) throw std::runtime_error(std::string(tr("PNG dañado: ")) + im.message);
    for (size_t i = 3; i < b.rgba.size() && !b.alpha; i += 4) b.alpha = b.rgba[i] != 255;
    return b;
}
struct JpegError { jpeg_error_mgr base; std::jmp_buf jump; char text[JMSG_LENGTH_MAX]; };
extern "C" void onJpegError(j_common_ptr c) {
    auto* e = reinterpret_cast<JpegError*>(c->err);
    c->err->format_message(c, e->text);
    std::longjmp(e->jump, 1);
}
extern "C" void onJpegMessage(j_common_ptr) {}
int exifOrientation(const JOCTET* p, size_t n) {
    if (n < 14 || std::memcmp(p, "Exif\0\0", 6)) return 1;
    p += 6; n -= 6;
    const bool big = p[0] == 'M';
    const auto u16 = [&](size_t i) -> uint32_t { return i + 2 > n ? 0 : big ? uint32_t(p[i] << 8 | p[i + 1]) : uint32_t(p[i + 1] << 8 | p[i]); };
    const auto u32 = [&](size_t i) -> uint32_t { return big ? u16(i) << 16 | u16(i + 2) : u16(i + 2) << 16 | u16(i); };
    const size_t dir = u32(4);
    if (dir > n) return 1;
    for (uint32_t i = 0, count = u16(dir); i < count; ++i) {
        const size_t e = dir + 2 + size_t(i) * 12;
        if (e + 12 > n) break;
        if (u16(e) == 0x0112) { const uint32_t v = u16(e + 8); return v >= 1 && v <= 8 ? int(v) : 1; }
    }
    return 1;
}
// Solo tipos de C entre setjmp y longjmp; los buffers los posee quien llama.
struct JpegHead { unsigned w, h; int channels, orientation; };
bool jpegRun(const std::string& d, JpegHead& head, uint8_t* rgb, JpegError& err) {
    jpeg_decompress_struct c;
    c.err = jpeg_std_error(&err.base);
    err.base.error_exit = onJpegError;
    err.base.output_message = onJpegMessage;
    if (setjmp(err.jump)) { jpeg_destroy_decompress(&c); return false; }
    jpeg_create_decompress(&c);
    jpeg_mem_src(&c, reinterpret_cast<const unsigned char*>(d.data()), static_cast<unsigned long>(d.size()));
    jpeg_save_markers(&c, JPEG_APP0 + 1, 0xFFFF);
    jpeg_read_header(&c, TRUE);
    head.w = c.image_width; head.h = c.image_height; head.channels = c.num_components; head.orientation = 1;
    for (jpeg_saved_marker_ptr m = c.marker_list; m; m = m->next)
        if (m->marker == JPEG_APP0 + 1 && head.orientation == 1) head.orientation = exifOrientation(m->data, m->data_length);
    if (rgb) {
        c.out_color_space = JCS_RGB;
        c.dct_method = JDCT_ISLOW;  // el método exacto: igual en todos los equipos
        jpeg_start_decompress(&c);
        while (c.output_scanline < c.output_height) {
            JSAMPROW row = rgb + size_t(c.output_scanline) * c.output_width * 3;
            jpeg_read_scanlines(&c, &row, 1);
        }
        jpeg_finish_decompress(&c);
    }
    jpeg_destroy_decompress(&c);
    return true;
}
Bitmap readJpeg(const std::string& d) {
    JpegHead h{};
    JpegError err;
    if (!jpegRun(d, h, nullptr, err)) throw std::runtime_error(std::string(tr("JPEG no válido: ")) + err.text);
    if (h.channels != 1 && h.channels != 3) throw std::runtime_error(tr("JPEG en CMYK: guárdalo antes en RGB"));
    checkSize(h.w, h.h);
    std::vector<uint8_t> rgb(size_t(h.w) * h.h * 3);
    if (!jpegRun(d, h, rgb.data(), err)) throw std::runtime_error(std::string(tr("JPEG dañado: ")) + err.text);
    Bitmap b;
    const int w = int(h.w), t = int(h.h), o = h.orientation;
    b.width = o > 4 ? t : w;
    b.height = o > 4 ? w : t;
    b.jpegChannels = o == 1 ? h.channels : 0;
    b.rgba.resize(size_t(w) * size_t(t) * 4);
    for (int y = 0; y < t; ++y)
        for (int x = 0; x < w; ++x) {
            int u = x, v = y;
            switch (o) {
                case 2: u = w - 1 - x; break;
                case 3: u = w - 1 - x; v = t - 1 - y; break;
                case 4: v = t - 1 - y; break;
                case 5: u = y; v = x; break;
                case 6: u = t - 1 - y; v = x; break;
                case 7: u = t - 1 - y; v = w - 1 - x; break;
                case 8: u = y; v = w - 1 - x; break;
                default: break;
            }
            const uint8_t* s = &rgb[(size_t(y) * size_t(w) + size_t(x)) * 3];
            uint8_t* q = &b.rgba[(size_t(v) * size_t(b.width) + size_t(u)) * 4];
            q[0] = s[0]; q[1] = s[1]; q[2] = s[2]; q[3] = 255;
        }
    return b;
}
}  // namespace
const char* imageExtension(const std::string& d) {
    if (d.size() > 8 && !std::memcmp(d.data(), "\x89PNG\r\n\x1a\n", 8)) return ".png";
    if (d.size() > 3 && !std::memcmp(d.data(), "\xff\xd8\xff", 3)) return ".jpg";
    return nullptr;
}
Bitmap decodeImage(const std::string& d) {
    const char* e = imageExtension(d);
    if (!e) throw std::runtime_error(tr("formato de imagen no admitido: usa PNG o JPEG"));
    return e[1] == 'p' ? readPng(d) : readJpeg(d);
}
std::string assetName(const std::string& bytes) {
    const char* ext = imageExtension(bytes);
    uint64_t h = 1469598103934665603ull;
    for (const char c : bytes) h = (h ^ static_cast<unsigned char>(c)) * 1099511628211ull;
    std::string name = "images/";
    for (int i = 60; i >= 0; i -= 4) name += "0123456789abcdef"[h >> i & 15];
    return name + "-" + std::to_string(bytes.size()) + (ext ? ext : "");
}
}  // namespace art
