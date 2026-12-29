// Lectura de imágenes PNG y JPEG del usuario.
#pragma once
#include <cstdint>
#include <string>
#include <vector>
namespace art {
struct Bitmap {
    int width = 0, height = 0;
    std::vector<uint8_t> rgba;   // sin premultiplicar
    bool alpha = false;          // hay algún píxel no opaco
    int jpegChannels = 0;        // 1 o 3 si el JPEG original se puede copiar tal cual a un PDF
};
// Lanza std::runtime_error si el formato no se admite, está dañado o es enorme.
// Aplica la orientación EXIF de las fotos de cámara o teléfono.
Bitmap decodeImage(const std::string& bytes);
// Archivo original y su contenido. Se comparte: copiar un proyecto no lo duplica.
struct Asset { std::string bytes; Bitmap image; };
std::string assetName(const std::string& bytes);       // "images/<huella>.png", según el contenido
const char* imageExtension(const std::string& bytes);  // ".png", ".jpg" o nullptr
}  // namespace art
