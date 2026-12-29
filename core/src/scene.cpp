#include "artcore/i18n.hpp"
#include "artcore/scene.hpp"
#include "artcore/body.hpp"
#include <algorithm>
#include <atomic>
#include <stdexcept>
namespace art {
Pose Camera::lookAt(const Vec3& eye, const Vec3& target, const Vec3& up) {
    const Vec3 back = normalized(eye - target);
    Vec3 right = cross(up, back);
    if (length(right) < 1e-9) right = cross({0, 1, 0}, back);  // mirada vertical
    right = normalized(right);
    const Vec3 u = cross(back, right);
    Mat4 m;
    const Vec3 col[4] = {right, u, back, eye};
    for (int j = 0; j < 4; ++j) { m.m[0][j] = col[j].x; m.m[1][j] = col[j].y; m.m[2][j] = col[j].z; }
    return Pose::fromMatrix(m);
}
void Camera::orbit(const Vec3& target, double yaw, double pitch) {
    // No pasa por los polos: la escena nunca queda cabeza abajo.
    const Vec3 d = normalized(pose.pos - target);
    const double elev = det::atan2(d.z, std::sqrt(d.x * d.x + d.y * d.y)), top = rad(89);
    if (elev - pitch > top || elev - pitch < -top) pitch = 0;
    const Quat q = Quat::axisAngle({0, 0, 1}, yaw) *
                   Quat::axisAngle(pose.rot.rotate({1, 0, 0}), pitch);
    pose.pos = target + q.rotate(pose.pos - target);
    pose.rot = (q * pose.rot).normalized();
}
void Camera::pan(double right, double up) { pose.pos = pose.pos + pose.rot.rotate({right, up, 0}); }
void Camera::dolly(double forward) { pose.pos = pose.pos + pose.rot.rotate({0, 0, -forward}); }

const Scene::Data& Scene::none() { static const Data empty; return empty; }
void Scene::own() {
    if (!d_) { d_ = std::make_shared<Data>(); return; }
    if (d_.use_count() > 1) {
        before_ = d_;                       // quien aún mire los de antes no se queda sin ellos
        d_ = std::make_shared<Data>(*d_);
    } else std::atomic_thread_fence(std::memory_order_acquire);   // otro hilo pudo soltar su copia ahora mismo
}
Id Scene::add(Node n) {
    n.id = next_;
    insert(std::move(n));
    return next_ - 1;
}
void Scene::insert(Node n) {
    own();
    if (n.id == 0 || n.id == UINT32_MAX || d_->index.count(n.id)) throw std::invalid_argument(tr("identificador de elemento no válido"));
    if (n.parent && !d_->index.count(n.parent)) throw std::invalid_argument(tr("el padre del elemento no existe"));
    next_ = std::max(next_, n.id + 1);
    d_->index[n.id] = uint32_t(d_->nodes.size());
    d_->nodes.push_back(std::move(n));
}
Node* Scene::find(Id id) {
    own();
    const auto it = d_->index.find(id);
    return it == d_->index.end() ? nullptr : &d_->nodes[it->second];
}
const Node* Scene::find(Id id) const {
    const auto it = index().find(id);
    return it == index().end() ? nullptr : &nodes()[it->second];
}
bool Scene::isAncestor(Id ancestor, Id node) const {
    for (const Node* n = find(node); n; n = find(n->parent))
        if (n->id == ancestor) return true;
    return false;
}
Id Scene::findByName(const std::string& wanted, Id under) const {
    for (const Node& n : nodes())
        if (n.name == wanted && (!under || isAncestor(under, n.id))) return n.id;
    return 0;
}
void Scene::remove(Id id) { prune({id}); }
void Scene::prune(const std::unordered_set<Id>& ids) {
    own();
    std::vector<char> dead(d_->nodes.size(), 0);
    for (size_t i = 0; i < d_->nodes.size(); ++i)
        dead[i] = ids.count(d_->nodes[i].id) || (d_->nodes[i].parent && dead[d_->index.at(d_->nodes[i].parent)]);
    std::vector<Node> keep;
    for (size_t i = 0; i < d_->nodes.size(); ++i)
        if (!dead[i]) keep.push_back(std::move(d_->nodes[i]));
    d_->nodes = std::move(keep);
    d_->index.clear();
    for (size_t i = 0; i < d_->nodes.size(); ++i) d_->index[d_->nodes[i].id] = uint32_t(i);
}
void Scene::reparent(Id id, Id parent, bool keepWorld) {
    Node* n = find(id);
    if (!n || (parent && !find(parent))) throw std::invalid_argument(tr("elemento inexistente"));
    if (parent && isAncestor(id, parent)) throw std::invalid_argument(tr("un elemento no puede colgar de sí mismo"));
    if (keepWorld) {
        const Mat4 w = worldMatrix(id);
        n->local = Pose::fromMatrix(parent ? worldMatrix(parent).rigidInverse() * w : w);
    }
    n->parent = parent;
    sortNodes();
}
Id Scene::unitOf(Id id) const {
    for (const Node* n = find(id); n; n = find(n->parent))
        if (!n->parent || n->unit || n->skinned() || n->jointed || !n->rig.empty()) return n->id;
    return 0;
}
Id Scene::findPart(const std::string& wanted, Id unit) const {
    for (const Node& n : nodes()) if (n.name == wanted && unitOf(n.id) == unit) return n.id;
    return 0;
}
void Scene::attach(Id unit, Id to, const Vec3* at) {
    reparent(unit, to);
    Node* n = find(unit);
    n->unit = true;
    if (at) n->local.pos = to ? worldMatrix(to).rigidInverse().point(*at) : *at;
}
void scaleShape(Node& n, double k) {
    if (k == 1 || n.shape.type == ShapeType::None) return;
    Vec3& d = n.shape.dims;
    const bool ball = n.shape.type == ShapeType::Ball, flat = n.shape.type == ShapeType::Plane || n.shape.type == ShapeType::Torus || n.shape.type == ShapeType::Arc;
    d.x *= k;
    if (!ball) d.y *= k;                        // en la pelota, y y z son proporciones
    if (!ball && !flat) d.z *= k;
    if (!n.pattern.empty()) n.patternSize *= k;
}
bool cutAway(const Node& n, const Mat4& world, const Camera& c) {
    if (n.cut == Node::Cut::No) return false;
    // Hacia la cámara, visto desde la pared; en una vista sin perspectiva solo cuenta hacia dónde mira.
    const Vec3 v = c.ortho ? world.rigidInverse().rotate(c.pose.rot.rotate({0, 0, 1})) : world.rigidInverse().point(c.pose.pos);
    const double e = c.ortho ? 1e-6 : 0;
    return n.cut == Node::Cut::FromBack ? v.y > e : n.cut == Node::Cut::FromFront ? v.y < -e : v.z > e;
}
void Scene::resize(Id unit, double size) {
    own();
    Node* r = find(unit);
    if (!r || r->body) throw std::invalid_argument(tr("este elemento no se puede cambiar de tamaño"));
    if (!(size >= 0.01 && size <= 100)) throw std::invalid_argument(tr("tamaño fuera de rango"));
    const double k = size / r->size;
    std::unordered_map<Id, bool> in;            // piezas cuyas medidas cambian
    for (Node& n : d_->nodes) {
        const auto p = in.find(n.parent);
        const bool root = n.id == unit, child = p != in.end() && p->second;
        if (!root && !child) continue;
        if (child) n.local.pos = n.local.pos * k;
        if (n.body) continue;
        in[n.id] = true;
        if (root || n.unit) n.size *= k;
        scaleShape(n, k);
    }
    r->size = size;
}
void Scene::rotateWorld(Id id, const Vec3& axis, double angle) {
    Node* n = find(id);
    if (!n) throw std::invalid_argument(tr("elemento inexistente"));
    // R_local' = R_padre^-1 * Q * R_padre * R_local
    const Quat p = n->parent ? Quat::fromMatrix(worldMatrix(n->parent)) : Quat{};
    n->local.rot = (p.conj() * Quat::axisAngle(axis, angle) * p * n->local.rot).normalized();
}
void Scene::sortNodes() {
    own();
    // Orden estable por niveles: recorre añadiendo los hijos de lo ya colocado.
    std::unordered_map<Id, std::vector<uint32_t>> kids;
    for (uint32_t i = 0; i < d_->nodes.size(); ++i) kids[d_->nodes[i].parent].push_back(i);
    std::vector<Node> out;
    out.reserve(d_->nodes.size());
    std::vector<uint32_t> stack(kids[0].rbegin(), kids[0].rend());
    while (!stack.empty()) {
        const uint32_t i = stack.back();
        stack.pop_back();
        const auto it = kids.find(d_->nodes[i].id);
        if (it != kids.end()) stack.insert(stack.end(), it->second.rbegin(), it->second.rend());
        out.push_back(std::move(d_->nodes[i]));
    }
    d_->nodes = std::move(out);
    for (uint32_t i = 0; i < d_->nodes.size(); ++i) d_->index[d_->nodes[i].id] = i;
}
Id Scene::copySubtree(const Scene& from, Id root, Id parent) {
    if (!from.find(root)) throw std::invalid_argument(tr("elemento inexistente"));
    // Se copia primero: "from" puede ser esta misma escena.
    std::vector<Node> src;
    for (const Node& n : from.nodes())
        if (from.isAncestor(root, n.id)) src.push_back(n);
    std::unordered_map<Id, Id> ids;
    for (Node& n : src) {
        const Id old = n.id;
        n.parent = old == root ? parent : ids.at(n.parent);
        ids[old] = add(std::move(n));
    }
    return ids.at(root);
}
bool Scene::bounds(Id root, Vec3& lo, Vec3& hi, bool own) const {
    lo = {1e30, 1e30, 1e30};
    hi = {-1e30, -1e30, -1e30};
    const std::vector<Mat4> w = worldMatrices();
    bool any = false;
    const auto take = [&](const Vec3& p) {
        lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
        hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
        any = true;
    };
    for (size_t i = 0; i < nodes().size(); ++i) {
        if ((nodes()[i].shape.type == ShapeType::None && !nodes()[i].skinned()) || !isAncestor(root, nodes()[i].id) || (own && unitOf(nodes()[i].id) != root)) continue;
        if (nodes()[i].skinned()) {
            const PosedSkin k = poseSkin(*this, i, w);
            for (const uint32_t v : k.skin->idx) take(k.pos[v]);
        }
        if (nodes()[i].shape.type != ShapeType::None) for (const Vec3& v : buildMesh(nodes()[i].shape).pos) take(w[i].point(v));
    }
    return any;
}
std::vector<Mat4> Scene::worldMatrices() const {
    std::vector<Mat4> w(nodes().size());
    for (size_t i = 0; i < nodes().size(); ++i) {
        const Node& n = nodes()[i];
        w[i] = n.parent ? w[index().at(n.parent)] * n.local.matrix() : n.local.matrix();
    }
    return w;
}
Mat4 Scene::worldMatrix(Id id) const {
    Mat4 w;
    for (const Node* n = find(id); n; n = find(n->parent)) w = n->local.matrix() * w;
    return w;
}
}  // namespace art
