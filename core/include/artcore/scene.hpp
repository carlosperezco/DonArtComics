// Escena: árbol de elementos, cámaras y luces. Sin dibujo y sin interfaz.
#pragma once
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "artcore/mesh.hpp"
namespace art {
struct Body;
struct Creature;
struct Face;
struct Building;
using Id = uint32_t;  // 0 = ninguno
struct Color { uint8_t r = 200, g = 200, b = 200; };

// Luz que sale de una pieza: farola, faro, sirena. Solo cuenta si la escena las tiene encendidas.
struct Lamp {
    double power = 1, reach = 8;     // intensidad y metros hasta donde llega
    double cone = 0;                 // grados de abertura; 0 = hacia todos lados
    Vec3 dir{0, -1, 0};              // hacia dónde apunta el cono, en el sistema de la pieza
    Color color{255, 226, 170};
    bool on() const { return power > 0; }
};

struct Node {
    Id id = 0, parent = 0;
    std::string name;
    Pose local;               // respecto al padre
    Shape shape;
    Color color;
    bool visible = true;      // también oculta a sus hijos
    bool castShadow = true;
    bool locked = false;      // el ratón lo ignora, con sus hijos (suelos, fondos)
    bool jointed = false;     // en la raíz: sus piezas se posan con el ratón
    std::string rig;          // en la raíz: esqueleto de la biblioteca
    std::string person;       // en la raíz: quién es; se repite en las escenas donde sale
    std::shared_ptr<const Body> body;  // en la raíz: piel continua sobre sus articulaciones
    std::shared_ptr<const Creature> creature;  // en la raíz: animal con piel continua
    std::shared_ptr<const Face> face;  // expresión actual de esa piel
    std::shared_ptr<const Building> building;  // en la raíz: edificio del que salen sus piezas
    bool made = false;        // pieza calculada: se guarda solo su nombre
    // Paredes que no estorban: desde fuera de la habitación no se dibujan, pero siguen ahí.
    enum class Cut : uint8_t { No, FromBack, FromFront, FromAbove } cut = Cut::No;    // desde +Y, -Y o +Z del nodo
    bool airy = false;        // deja pasar el sol, aunque oscurece los rincones y para las lámparas
    std::shared_ptr<const Lamp> lamp;  // da luz a lo que tiene cerca
    std::string pattern;      // dibujo de la superficie: ladrillo, teja, madera...
    double patternSize = 1;
    Color second{255, 255, 255};  // segundo color del dibujo
    bool inked = true;        // con línea de contorno (chispas, polvo y cuerdas finas: sin ella)
    double shine = 0;         // brillo: 0 mate, 1 metal pulido
    bool unit = false;        // conjunto completo (espada, chispas) aunque cuelgue de otro
    bool skinned() const { return body || creature; }
    double size = 1;          // en la raíz de un conjunto: aumento ya aplicado a sus medidas
    bool joinOutline = false; // comparte contorno con el padre (sin línea en la unión)
};

// Multiplica las medidas de la forma y de su dibujo.
void scaleShape(Node& n, double k);

struct Camera {
    std::string name;
    Pose pose;                // mira hacia -Z local, +Y local es arriba
    double fovY = rad(40);
    double nearZ = 0.05;
    bool ortho = false;       // vistas superior y laterales
    double orthoHeight = 10;

    static Pose lookAt(const Vec3& eye, const Vec3& target, const Vec3& up = {0, 0, 1});
    void orbit(const Vec3& target, double yaw, double pitch);
    void pan(double right, double up);
    void dolly(double forward);
};

// La cámara está al otro lado de una pared: no se dibuja, ni lo que cuelga de ella.
bool cutAway(const Node& n, const Mat4& world, const Camera& c);

struct Light {
    std::string name;
    Vec3 toLight{0.4, -0.6, 0.7};  // dirección hacia la fuente (sol)
    double intensity = 1;
    bool shadows = true;
};

// Tiempo que hace: cada valor va de 0 a 1; el viento, de -1 (hacia la izquierda) a 1.
struct Weather {
    double rain = 0, snow = 0, fog = 0, cloud = 0, wind = 0, night = 0;
    bool any() const { return rain != 0 || snow != 0 || fog != 0 || cloud != 0 || wind != 0 || night != 0; }
};

class Scene {
public:
    std::string name;
    std::vector<Camera> cameras;
    std::vector<Light> lights;
    Color skyTop{150, 200, 235}, skyBottom{235, 245, 250};
    Weather weather;
    static constexpr double kLoose = 0.6;
    double loose = kLoose;    // soltura del fondo en los estilos 2D: 0, tan preciso como lo cercano; 1, apenas esbozado
    bool lamps = false;       // luces de las piezas (farolas, faros...) encendidas

    Id add(Node n);                              // asigna identificador
    void insert(Node n);                         // conserva el suyo (carga)
    void remove(Id id);                          // y toda su descendencia
    void prune(const std::unordered_set<Id>& ids);   // quita varios elementos, con su descendencia
    void reorder() { sortNodes(); }                  // tras cambiar padres a mano
    void reparent(Id id, Id parent, bool keepWorld = true);
    // Conjunto al que pertenece una pieza: el más cercano hacia la raíz. La espada
    // que lleva un personaje es un conjunto distinto del personaje.
    Id unitOf(Id id) const;
    Id findPart(const std::string& wanted, Id unit) const;   // sin mirar en lo que lleva unido
    // Une un conjunto a una pieza (0 = lo suelta). Sin "at" se queda donde está;
    // con "at", su origen pasa a ese punto del sistema global.
    void attach(Id unit, Id to, const Vec3* at = nullptr);
    // Tamaño del conjunto respecto al original, con lo que lleva unido. Los
    // personajes con cuerpo se miden en cm: aquí solo cambian de sitio.
    void resize(Id unit, double size);
    // Gira un elemento sobre su origen, con el eje dado en el sistema global.
    void rotateWorld(Id id, const Vec3& axis, double angle);
    Id copySubtree(const Scene& from, Id root, Id parent);
    Node* find(Id id);
    const Node* find(Id id) const;
    Id findByName(const std::string& wanted, Id under = 0) const;
    bool isAncestor(Id ancestor, Id node) const;
    // Garantía: el padre siempre está antes que el hijo.
    const std::vector<Node>& nodes() const { return data().nodes; }
    // T_mundo = T_padre * T_local, en una sola pasada.
    // Caja envolvente, en el sistema global, de un elemento con sus piezas.
    // Devuelve falso si no tiene ninguna forma.
    bool bounds(Id root, Vec3& lo, Vec3& hi, bool own = false) const;  // own: sin lo que lleva unido
    std::vector<Mat4> worldMatrices() const;
    Mat4 worldMatrix(Id id) const;

private:
    // Copiar una escena no copia sus elementos: se comparten hasta que una de las dos cambia.
    // Un Node* deja de servir para escribir si después se copia la escena: hay que volver a pedirlo.
    struct Data { std::vector<Node> nodes; std::unordered_map<Id, uint32_t> index; };
    static const Data& none();
    const Data& data() const { return d_ ? *d_ : none(); }
    const std::unordered_map<Id, uint32_t>& index() const { return data().index; }
    void own();
    void sortNodes();
    std::shared_ptr<Data> d_;
    std::shared_ptr<const Data> before_;
    Id next_ = 1;
};
}  // namespace art
