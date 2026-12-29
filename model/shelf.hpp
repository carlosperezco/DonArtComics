// Biblioteca para elegir: secciones, búsqueda, miniaturas y mesa de prueba. Sin interfaz.
#pragma once
#include "compose.hpp"
namespace comic {
enum class Section : uint8_t { People, Fantasy, Animals, Objects, Structures, Ground };
constexpr size_t kSections = 6;
const char* sectionName(Section s);

struct ShelfItem {
    std::string ref, name, group;
    Section section = Section::Objects;
    bool mine = false;                  // guardado por el usuario
};
// Todos los elementos que se pueden poner en una escena, por sección, grupo y nombre.
// La sección sale del campo "section" del archivo o, si no lo dice, de su grupo y su contenido.
std::vector<ShelfItem> shelfItems(const art::Library& lib);
// Sin mayúsculas ni acentos, para buscar. Cada palabra buscada debe estar en el nombre o en el grupo.
std::string plainText(const std::string& s);
bool matches(const ShelfItem& i, const std::string& wanted);

// Favoritos y últimos usados, en un archivo del usuario.
struct ShelfNotes {
    std::vector<std::string> favorites, recent;      // lo más reciente, primero
    bool favorite(const std::string& ref) const;
    void toggle(const std::string& ref);
    void used(const std::string& ref);
};
ShelfNotes loadNotes(const art::fs::path& file);     // vacío si no existe o no se entiende
void saveNotes(const ShelfNotes& n, const art::fs::path& file);

// Escena de prueba con un solo elemento, para verlo y cambiarlo antes de añadirlo.
struct Bench { Comic comic; art::Id root = 0; };
Bench makeBench(const art::Library& lib, const std::string& ref, const std::string& style, double aspect);
Bench makeBench(const Comic::Person& who, const std::string& style, double aspect);
// Coloca la cámara para ver el elemento entero, de tres cuartos.
void frameItem(const art::Scene& s, art::Id id, Panel& view);

// Cambia cuando un dibujo nuevo haría viejas las miniaturas guardadas.
std::string thumbKey(const art::Library& lib, const std::string& ref, const art::Json& style, int size);
art::Image thumbnail(const Bench& b, const art::Style& style, int size, int threads = 1, std::function<bool()> cancelled = {});

// Terreno editable de una escena (0 si no tiene).
art::Id terrainOf(const art::Scene& s);
// Pone en una escena del cómic el elemento de otra, tal como está. Un personaje que ya sale en el
// cómic con otro aspecto entra como un personaje distinto. air: en el aire, como las chispas.
// where: en ese sitio del plano y apoyado en el suelo; si no se dice, donde haya hueco.
struct Spot;
art::Id adopt(Comic& c, uint32_t scene, const Panel& view, const art::Scene& from, art::Id root, bool air = false, const Spot* where = nullptr);

// Colores de un objeto, del que más piezas tiene al que menos, y cambio de uno por otro.
std::vector<art::Color> objectColors(const art::Scene& s, art::Id unit);
void recolor(art::Scene& s, art::Id unit, art::Color from, art::Color to);
}  // namespace comic
