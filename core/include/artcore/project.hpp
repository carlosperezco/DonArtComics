// Proyecto en disco y biblioteca de elementos (carpetas con JSON).
#pragma once
#include "artcore/body.hpp"
#include "artcore/io.hpp"
#include "artcore/json.hpp"
#include "artcore/rig.hpp"
#include "artcore/scene.hpp"
namespace art {
struct Project {
    static constexpr int kVersion = 1;
    std::string title, author;
    std::vector<Scene> scenes;
};
Json sceneToJson(const Scene& s);
Scene sceneFromJson(const Json& j);
// Muebles de una habitación: los que cuelgan de ella y los sueltos que están dentro (sin personas).
std::vector<Id> furnitureOf(const Scene& s, Id room);
// Elemento de biblioteca con el edificio o la habitación y sus muebles, tal como están.
Json furnishedToJson(const Scene& s, Id room, const std::string& name, const std::string& group);
Json cameraToJson(const Camera& c);
Camera cameraFromJson(const Json& j);
Json sculptToJson(const Sculpt& s);
Sculpt sculptFromJson(const Json& j);
Json colorToJson(Color c);
Color colorFromJson(const Json& j, Color def);
// Cada aplicación guarda sus datos en entradas propias del mismo ZIP ("extras").
// Así la de animación puede abrir las escenas de un cómic.
void saveProject(const Project& p, const fs::path& file, const std::vector<ZipEntry>& extras = {});
Project loadProject(const fs::path& file, std::vector<ZipEntry>* extras = nullptr);

// La biblioteca es una carpeta. Añadir un elemento = añadir un .json.
class Library {
public:
    // user: segunda carpeta con lo que añade el usuario (puede no existir).
    explicit Library(fs::path root, fs::path user = {}) : root_(std::move(root)), user_(std::move(user)) {}
    RigBook loadRigs() const;
    Json resolveWear(const Json& wear) const;
    Json resolveBody(const Json& body) const;
    // Cuerpo completo: ropa y dibujos incrustados e imágenes cargadas.
    Body makeBody(const Json& body, const Body* base = nullptr) const;
    std::vector<std::string> list(const std::string& category) const;  // ordenada
    Json load(const std::string& ref) const;                           // "objects/casa"
    bool mine(const std::string& ref) const;                           // está en la carpeta del usuario
    // Inserta una copia del elemento en la escena y devuelve su raíz.
    Id instantiate(Scene& s, const std::string& ref, const std::string& name, const Pose& at, Id parent = 0, int depth = 0) const;
    Id place(Scene& s, const Json& instance, Id holder = 0, int depth = 0) const;    // como en una receta
    // Escena descrita en texto: instancias de biblioteca, cámaras y luces.
    Scene buildScene(const Json& recipe) const;
private:
    fs::path root_, user_;
};
}  // namespace art
