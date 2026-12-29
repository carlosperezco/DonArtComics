#include "artcore/i18n.hpp"
#include "artcore/seat.hpp"
#include <algorithm>
#include <stdexcept>
#include "artcore/body.hpp"
namespace art {
bool findSeat(const Scene& s, Id unit, const Vec3& near_, Seat& out) {
    const Node* root = s.find(unit);
    if (!root) return false;
    const std::vector<Mat4> world = s.worldMatrices();
    // Se trabaja en los ejes del mueble, sin inclinación: -Y es su frente.
    const Vec3 y = s.worldMatrix(unit).rotate({0, 1, 0});
    const Vec3 back = length(Vec3{y.x, y.y, 0}) > 1e-6 ? normalized(Vec3{y.x, y.y, 0}) : Vec3{0, 1, 0}, side{back.y, -back.x, 0};
    const auto local = [&](const Vec3& p) { return Vec3{dot(p, side), dot(p, back), p.z}; };
    std::vector<Vec3> tri;                       // de tres en tres, mirando hacia arriba
    Vec3 lo{1e30, 1e30, 1e30}, hi{-1e30, -1e30, -1e30};
    for (size_t i = 0; i < s.nodes().size(); ++i) {
        const Node& n = s.nodes()[i];
        if (n.shape.type == ShapeType::None || !n.visible || !s.isAncestor(unit, n.id)) continue;
        const Mesh m = buildMesh(n.shape);
        std::vector<Vec3> p(m.pos.size());
        for (size_t k = 0; k < p.size(); ++k) {
            p[k] = local(world[i].point(m.pos[k]));
            lo = {std::min(lo.x, p[k].x), std::min(lo.y, p[k].y), std::min(lo.z, p[k].z)};
            hi = {std::max(hi.x, p[k].x), std::max(hi.y, p[k].y), std::max(hi.z, p[k].z)};
        }
        for (size_t t = 0; t + 2 < m.idx.size(); t += 3) {
            const Vec3 &a = p[m.idx[t]], &b = p[m.idx[t + 1]], &c = p[m.idx[t + 2]], q = cross(b - a, c - a);
            if (q.z * q.z > 0.4 * dot(q, q)) { tri.push_back(a); tri.push_back(b); tri.push_back(c); }
        }
    }
    if (tri.empty()) return false;
    // Mapa de alturas: lo más alto de cada casilla.
    const double cell = std::max(0.03, std::max(hi.x - lo.x, hi.y - lo.y) / 400);
    const int nx = int((hi.x - lo.x) / cell) + 1, ny = int((hi.y - lo.y) / cell) + 1;
    std::vector<double> top(size_t(nx) * size_t(ny), -1e30);
    const auto at = [&](int i, int j) { return size_t(j) * size_t(nx) + size_t(i); };
    for (size_t t = 0; t < tri.size(); t += 3) {
        const Vec3 &a = tri[t], &b = tri[t + 1], &c = tri[t + 2];
        const double area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
        if (std::fabs(area) < 1e-12) continue;
        const int i0 = std::max(0, int(std::ceil((std::min({a.x, b.x, c.x}) - lo.x) / cell - 0.5))), i1 = std::min(nx - 1, int((std::max({a.x, b.x, c.x}) - lo.x) / cell - 0.5));
        const int j0 = std::max(0, int(std::ceil((std::min({a.y, b.y, c.y}) - lo.y) / cell - 0.5))), j1 = std::min(ny - 1, int((std::max({a.y, b.y, c.y}) - lo.y) / cell - 0.5));
        for (int j = j0; j <= j1; ++j) for (int i = i0; i <= i1; ++i) {
            const double px = lo.x + (i + 0.5) * cell, py = lo.y + (j + 0.5) * cell;
            const double u = ((b.x - px) * (c.y - py) - (b.y - py) * (c.x - px)) / area, v = ((c.x - px) * (a.y - py) - (c.y - py) * (a.x - px)) / area, w = 1 - u - v;
            if (u < -1e-9 || v < -1e-9 || w < -1e-9) continue;
            double& q = top[at(i, j)];
            q = std::max(q, u * a.z + v * b.z + w * c.z);
        }
    }
    // Las rendijas entre tablas o cojines no cortan el asiento.
    const int slit = std::max(1, int(0.05 / cell));
    for (const auto& d : {std::pair{0, 1}, std::pair{1, 0}}) {
        const std::vector<double> was = top;
        for (int j = 0; j < ny; ++j) for (int i = 0; i < nx; ++i) {
            double a = -1e30, b = -1e30;
            for (int k = 1; k <= slit; ++k) {
                const int p = i - d.first * k, q = j - d.second * k, r = i + d.first * k, t = j + d.second * k;
                if (p >= 0 && q >= 0) a = std::max(a, was[at(p, q)]);
                if (r < nx && t < ny) b = std::max(b, was[at(r, t)]);
            }
            const double z = std::min(a, b);
            if (z > was[at(i, j)] && std::fabs(a - b) < 0.02) top[at(i, j)] = z;
        }
    }
    // Llanos: casillas vecinas casi a la misma altura.
    const Vec3 aim = local(near_);
    std::vector<int> zone(top.size(), -1);
    double best = 1e30;
    int chosen = -1, count = 0;
    std::vector<std::pair<int, int>> todo;
    for (int j = 0; j < ny; ++j) for (int i = 0; i < nx; ++i) {
        const double h = top[at(i, j)] - lo.z;
        if (zone[at(i, j)] >= 0 || h < 0.15 || h > 0.95) continue;
        int x0 = i, x1 = i, y0 = j, y1 = j, cells = 0;
        double gap = 1e30;
        zone[at(i, j)] = count;
        todo = {{i, j}};
        while (!todo.empty()) {
            const auto [a, b] = todo.back();
            todo.pop_back();
            ++cells;
            x0 = std::min(x0, a); x1 = std::max(x1, a); y0 = std::min(y0, b); y1 = std::max(y1, b);
            const double dx = lo.x + (a + 0.5) * cell - aim.x, dy = lo.y + (b + 0.5) * cell - aim.y, dz = top[at(a, b)] - aim.z;
            gap = std::min(gap, dx * dx + dy * dy + 0.25 * dz * dz);
            const int step[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
            for (const auto& d : step) {
                const int p = a + d[0], q = b + d[1];
                if (p < 0 || q < 0 || p >= nx || q >= ny || zone[at(p, q)] >= 0) continue;
                const double g = top[at(p, q)];
                if (std::fabs(g - top[at(a, b)]) > 0.025 || g - lo.z < 0.15 || g - lo.z > 0.95) continue;
                zone[at(p, q)] = count;
                todo.push_back({p, q});
            }
        }
        const bool room = (x1 - x0 + 1) * cell >= 0.25 && (y1 - y0 + 1) * cell >= 0.25 && cells * cell * cell >= 0.05;
        if (room && gap < best - 1e-9) { best = gap; chosen = count; }
        ++count;
    }
    if (chosen < 0) return false;
    // Dónde cae el punto dentro del llano: el centro de la fila y la columna más cercanas con sitio.
    const auto in = [&](int i, int j) { return i >= 0 && j >= 0 && i < nx && j < ny && zone[at(i, j)] == chosen; };
    int ci = 0, cj = 0;
    double least = 1e30;
    const int half = std::max(1, int(0.13 / cell));                       // media cadera a cada lado
    for (const int reach : {half, half / 2, 0}) {
        for (int j = 0; j < ny; ++j) for (int i = 0; i < nx; ++i) {
            if (!in(i, j) || !in(i - reach, j) || !in(i + reach, j) || !in(i, j - reach) || !in(i, j + reach)) continue;
            const double dx = lo.x + (i + 0.5) * cell - aim.x, dy = lo.y + (j + 0.5) * cell - aim.y;
            if (dx * dx + dy * dy < least - 1e-12) { least = dx * dx + dy * dy; ci = i; cj = j; }
        }
        if (least < 1e30) break;
    }
    // Hacia el borde libre más próximo; el frente del mueble tiene preferencia.
    const int dirs[4][2] = {{0, -1}, {1, 0}, {-1, 0}, {0, 1}};
    double cost = 1e30;
    const double height = top[at(ci, cj)];
    for (int d = 0; d < 4; ++d) {
        const int di = dirs[d][0], dj = dirs[d][1];
        int go = 0, rear = 0;
        while (in(ci + di * (go + 1), cj + dj * (go + 1))) ++go;
        while (in(ci - di * (rear + 1), cj - dj * (rear + 1))) ++rear;
        double wall = 0;                                                  // lo que estorba a las piernas por ese lado
        for (int k = go + 1; k <= go + std::max(2, int(0.15 / cell)); ++k) {
            const int i = ci + di * k, j = cj + dj * k;
            if (i >= 0 && j >= 0 && i < nx && j < ny && top[at(i, j)] > height + 0.06) wall = std::max(wall, top[at(i, j)] - height);
        }
        const double c = (go + 0.5) * cell + (d == 0 ? 0 : 0.35) + (wall <= 0 ? 0 : wall < 0.3 ? 0.2 : 100);      // la bandeja de una trona no impide sentarse
        if (c >= cost) continue;
        cost = c;
        const double ex = lo.x + (ci + 0.5 + di * (go + 0.5)) * cell, ey = lo.y + (cj + 0.5 + dj * (go + 0.5)) * cell;
        out.edge = side * ex + back * ey + Vec3{0, 0, height};
        out.forward = side * double(di) + back * double(dj);
        out.depth = (go + rear + 1) * cell;
    }
    out.floor = lo.z;
    return true;
}
void sit(Scene& s, Id person, const Rig& rig, const Json& pose, const Seat& seat) {
    if (!s.find(person) || !s.find(person)->body) throw std::invalid_argument(tr("solo se pueden sentar personas"));
    const auto placeRoot = [&](const Pose& p) {
        Node* n = s.find(person);
        n->local = n->parent ? Pose::fromMatrix(s.worldMatrix(n->parent).rigidInverse() * p.matrix()) : p;
    };
    // Mira hacia donde caen las piernas: los personajes miran a -Y.
    Pose at;
    at.rot = Quat::axisAngle({0, 0, 1}, det::atan2(seat.forward.x, -seat.forward.y));
    at.pos = {seat.edge.x, seat.edge.y, seat.floor};
    placeRoot(at);
    applyPose(s, person, rig, pose);
    const Id left = s.findPart("muslo_izq", person), right = s.findPart("muslo_der", person), knee = s.findPart("pantorrilla_izq", person);
    if (!left || !right || !knee) throw std::invalid_argument(tr("a este personaje le falta el esqueleto"));
    const Vec3 hip = (s.worldMatrix(left).translation() + s.worldMatrix(right).translation()) * 0.5;
    const double thigh = length(s.worldMatrix(knee).translation() - s.worldMatrix(left).translation());
    const double in = std::max(0.08, std::min(thigh * 0.88, seat.depth - thigh * 0.32));   // de la cadera al borde
    const Vec3 to = seat.edge - seat.forward * in;
    const auto lowest = [&](bool feet) {
        size_t root = 0;
        while (s.nodes()[root].id != person) ++root;
        const PosedSkin k = poseSkin(s, root, s.worldMatrices(), 0);
        double z = 1e30;
        for (size_t t = 0; t < k.skin->idx.size(); ++t) {
            const std::string& b = k.skin->bones[k.skin->owner[t / 3]].name;
            const bool want = feet ? b.rfind("pie", 0) == 0 || b.rfind("dedos", 0) == 0 : b == "cadera" || b.rfind("muslo", 0) == 0;
            if (want) z = std::min(z, k.pos[k.skin->idx[t]].z);
        }
        return z;
    };
    const auto shift = [&](const Vec3& d) {
        Node* n = s.find(person);
        n->local.pos = n->local.pos + (n->parent ? s.worldMatrix(n->parent).rigidInverse().rotate(d) : d);
    };
    shift({to.x - hip.x, to.y - hip.y, 0});
    if (const double z = lowest(false); z < 1e29) shift({0, 0, seat.edge.z - 0.012 - z});   // la tela cede un poco
    // Piernas largas para un asiento bajo: los pies suben hasta el suelo y se adelantan.
    if (const double z = lowest(true); z < seat.floor - 0.004) {
        const double up = seat.floor - z;
        for (const char* foot : {"pie_izq", "pie_der"}) {
            const Id f = s.findPart(foot, person);
            const Chain* c = rig.chainOf(foot);
            if (!f || !c) continue;
            const Quat keep = Quat::fromMatrix(s.worldMatrix(f));
            reach(s, person, rig, *c, s.worldMatrix(f).translation() + Vec3{0, 0, up} + seat.forward * std::min(up * 0.9, thigh * 0.5), true);
            Node* n = s.find(f);                                          // la planta sigue llana
            n->local.rot = (Quat::fromMatrix(s.worldMatrix(n->parent)).conj() * keep).normalized();
            limitJoint(s, f, rig);
        }
    }
}
}  // namespace art
