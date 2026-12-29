// Vestuario: qué sitio ocupa cada prenda, en qué orden se superponen y cómo
// se pone un conjunto. Las prendas siguen siendo piezas sueltas de Body::wear.
#pragma once
#include <map>
#include <string>
#include <vector>
#include "artcore/body.hpp"
#include "artcore/project.hpp"
namespace comic {
struct Garment {
    std::string ref, name, group;
    std::string slot;           // dos prendas con el mismo sitio se sustituyen; vacío: se acumulan
    double layer = 50;          // menor = más pegada a la piel
};
class Wardrobe {
public:
    explicit Wardrobe(const art::Library& lib);
    const std::vector<Garment>& all() const { return all_; }
    std::vector<std::string> groups() const;               // sin peinados ni barbas
    // Datos de una prenda puesta. Los cómics anteriores no guardaban sitio ni capa: se buscan por su nombre.
    Garment of(const art::Json& worn) const;
    // Pone una prenda en su capa. Devuelve el nombre de la que sustituye, o "".
    std::string put(art::Body& b, const art::Json& garment) const;
    // Cambia toda la ropa por la del conjunto; pelo, barba, gafas y joyas se quedan.
    void dress(art::Body& b, const std::vector<art::Json>& outfit) const;
    // La ropa puesta, como conjunto para la biblioteca.
    art::Json outfit(const art::Body& b, const std::string& name) const;
    static bool isHair(const Garment& g) { return g.group == kHair || g.group == kBeard; }
    static constexpr const char *kHair = "Peinados", *kBeard = "Barbas y bigotes";
private:
    static bool stays(const Garment& g);
    std::vector<Garment> all_;
    std::map<std::string, size_t> byName_;
};
}  // namespace comic
