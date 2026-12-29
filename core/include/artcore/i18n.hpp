// Idioma de los textos que ve el usuario. En el código están en español, que es además la clave;
// las traducciones son datos: library/i18n/en.json, it.json...
#pragma once
#include <string>
#include "artcore/io.hpp"
namespace art {
const char* tr(const char* text);              // el mismo texto si no hay traducción; el resultado vale siempre
std::string tr(const std::string& text);
// Para nombres de piezas: «cajón 2 · tirador» se traduce por partes y conserva los números.
std::string trName(const std::string& name);
// Desde el hilo de la ventana; los demás pueden seguir traduciendo. "es", o un idioma sin archivo, deja el español.
void useLanguage(const fs::path& library, const std::string& code);
const std::string& language();
// De una lista de preferencias del sistema ("it_IT.UTF-8", "es"...), el primero que se conoce; si no, inglés.
std::string pickLanguage(const std::vector<std::string>& wanted);
struct Language { const char *code, *name; };
const std::vector<Language>& languages();
}
