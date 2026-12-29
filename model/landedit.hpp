// Dibujar un terreno punto a punto: lo que pasa con cada clic, sin interfaz.
// Todo está en metros, visto desde arriba (+Y hacia arriba). reach: lo que se considera «encima» de un punto.
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include "artcore/scene.hpp"
#include "artcore/terrain.hpp"
namespace comic {
class LandEdit {
public:
    enum class Tool { Select, Zone, Beyond, Road, Crossing };
    explicit LandEdit(art::Terrain t = {});
    const art::Terrain& land() const { return land_; }
    Tool tool() const { return tool_; }
    void setTool(Tool t);                                // termina lo que se estuviera dibujando sin guardarlo
    int chosen() const { return chosen_; }               // elemento elegido; -1: ninguno, el fondo
    int point() const { return point_; }                 // punto elegido; -1: ninguno
    const art::LandItem* item() const { return chosen_ < 0 ? nullptr : &land_.items[size_t(chosen_)]; }
    void choose(int i);
    double grid = 0;                                     // cuadrícula a la que se ajustan los puntos; 0: libre

    // Lo que se está dibujando
    const art::LandItem& draft() const { return draft_; }
    bool drawing() const { return !draft_.points.empty(); }
    bool canClose() const { return draft_.points.size() >= draft_.least(); }
    bool closing() const { return closing_; }            // el ratón está sobre el primer punto
    art::Point2 mouse() const { return mouse_; }
    void prepare(const art::LandItem& like);             // material, ancho... de lo próximo que se dibuje

    // Ratón. twice: segundo clic de un doble clic, en el mismo sitio.
    void press(art::Point2 p, double reach, bool twice = false);
    void move(art::Point2 p, double reach);              // con el botón suelto
    void drag(art::Point2 p);
    void release();
    // Teclado y botones
    bool finish();                                       // cierra la zona o termina la calle; false: aún no se puede
    bool back();                                         // quita el último punto
    void cancel();
    bool eraseItem();
    bool erasePoint();                                   // el elegido, si quedan bastantes
    bool raise(bool up);                                 // cambia el orden de las zonas
    void duplicate();
    // Cambia el terreno; los cambios seguidos con la misma clave se deshacen juntos.
    void change(const char* key, const std::function<void(art::Terrain&)>& f);
    bool undo();
    bool redo();
    bool canUndo() const { return drawing() || !undo_.empty(); }
    bool canRedo() const { return !drawing() && !redo_.empty(); }
    bool touched() const { return touched_; }            // hay cambios desde que se abrió
    std::string takeMessage() { return std::exchange(message_, {}); }

    // Puntos medios de los bordes del elegido: arrastrarlos añade un punto.
    std::vector<art::Point2> middles() const;
    int hit(art::Point2 p, double reach) const;          // elemento bajo el ratón, el de más arriba
private:
    art::Point2 fit(art::Point2 p) const;
    void keep(const char* key);
    bool sound(const art::LandItem& i) const;            // su borde no se cruza
    void restore(std::shared_ptr<const art::Terrain> t);
    art::Terrain land_;
    std::vector<std::shared_ptr<const art::Terrain>> undo_, redo_;
    art::LandItem draft_, like_;
    Tool tool_ = Tool::Select;
    int chosen_ = -1, point_ = -1;
    bool closing_ = false, dragging_ = false, moved_ = false, touched_ = false;
    art::Point2 mouse_, from_;
    std::vector<art::Point2> start_;
    double reach_ = 0;
    std::string message_, last_;
};
// Suelos de los de antes, de una pieza: los sustituye el terreno nuevo.
std::vector<art::Id> oldGrounds(const art::Scene& s);
// Pone el terreno en la escena, o cambia el que tiene. Lo que estaba apoyado en el suelo sigue apoyado.
art::Id applyTerrain(art::Scene& s, const art::Terrain& t, bool dropOld = true, const std::string& name = "");
}  // namespace comic
