// Esqueletos: postura de reposo, límites de cada articulación, cinemática
// inversa y aplicación de poses y expresiones. Todo se describe en la biblioteca.
#pragma once
#include <map>
#include "artcore/json.hpp"
#include "artcore/scene.hpp"
namespace art {
// El hueso va por el eje +Z local. Un giro r respecto al reposo se separa en
// balanceo (hacia dónde apunta el hueso) y torsión (giro sobre sí mismo).
struct Joint {
    enum class Type : uint8_t { Free, Ball, Hinge };
    Type type = Type::Free;
    Quat rest;
    // Grados convertidos a radianes. Ball: alcance del balanceo hacia -x, +x,
    // -y, +y. Hinge: x0..x1 es el giro permitido alrededor del eje X.
    double x0 = 0, x1 = 0, y0 = 0, y1 = 0, twist0 = 0, twist1 = 0;
    Quat clamp(const Quat& local) const;
};
struct Chain { std::string end, lower, upper; };  // mano, antebrazo, brazo
struct Rig {
    std::string name;
    std::map<std::string, Joint> joints;
    std::vector<Chain> chains;
    std::string hips;                             // al moverla, los pies se quedan en su sitio
    std::vector<std::string> pinned;
    std::map<std::string, bool> swaps;            // piezas que una pose muestra u oculta, y su estado normal (alas)
    static Rig fromJson(const Json& j);
    const Joint* joint(const std::string& n) const { const auto i = joints.find(n); return i == joints.end() ? nullptr : &i->second; }
    const Chain* chainOf(const std::string& end) const;
};
using RigBook = std::map<std::string, Rig>;
// Esqueleto del conjunto que cuelga de root, o nullptr. Los personajes de
// proyectos antiguos no lo indican y se reconocen por los nombres de sus piezas.
const Rig* rigOf(const Scene& s, Id root, const RigBook& rigs);

bool limitJoint(Scene& s, Id node, const Rig& rig);   // cierto si tuvo que corregir
// Lleva el extremo de la cadena al punto dado (sistema global) o lo más cerca posible.
void reach(Scene& s, Id root, const Rig& rig, const Chain& c, const Vec3& target, bool limits);
void moveHips(Scene& s, Id root, const Rig& rig, const Vec3& delta, bool limits);
// Pose: vuelve al reposo, gira las articulaciones indicadas y apoya en el suelo.
void applyPose(Scene& s, Id root, const Rig& rig, const Json& pose);
Json poseToJson(const Scene& s, Id root, const Rig& rig, const std::string& name, const std::string& rigName);
// Forma de la mano (puño, abierta...): solo cambia los dedos de un lado ("izq", "der").
void applyHand(Scene& s, Id root, const Rig& rig, const Json& hand, const std::string& side);
void mirrorPose(Scene& s, Id root, const Rig& rig);
// Gesto de un animal: boca, párpados y orejas, en proporción a lo que cada uno puede moverlos.
void applyGesture(Scene& s, Id root, const Rig& rig, const Json& gesture);
// Expresión: posiciones y medidas en proporción a la cabeza.
void applyExpression(Scene& s, Id root, const Rig& rig, const Json& face);
}  // namespace art
