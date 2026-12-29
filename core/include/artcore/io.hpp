// Archivos: lectura, escritura segura, ZIP y PNG (solo depende de zlib).
#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>
namespace art {
namespace fs = std::filesystem;
// Rutas <-> UTF-8. Encapsulan la diferencia entre C++17 y C++20 (char8_t).
fs::path pathFromUtf8(const std::string& s);
std::string pathToUtf8(const fs::path& p);
struct Image {
    int width = 0, height = 0;
    std::vector<uint8_t> rgb;
    uint64_t hash() const;  // de los píxeles, no del PNG
};
std::string readFile(const fs::path& p, size_t maxBytes = size_t(1) << 30);
// Escribe en un temporal y lo renombra: un fallo no destruye el archivo anterior.
void writeFile(const fs::path& p, std::string_view data);

struct ZipEntry { std::string name, data; };
std::string zipWrite(const std::vector<ZipEntry>& entries, bool compress = true);
std::vector<ZipEntry> zipRead(std::string_view zip, size_t maxTotal = size_t(1) << 30);

std::string pngEncode(const Image& im, double dpi);

std::string zlibCompress(std::string_view data);
std::string pngRows(const Image& im);  // filas filtradas y comprimidas (PNG y PDF)
}  // namespace art
