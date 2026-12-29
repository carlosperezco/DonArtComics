// Dibujo en 2D sobre la maqueta: tinta y color plano, o bolígrafo con tramas.
// Son métodos de Renderer (render.cpp lo incluye). Primero se resuelve qué se ve
// en cada píxel; después se simplifican las sombras y se trazan contornos, cara,
// pelo y pliegues con un pincel. Todo es función pura de la escena y del tamaño.
struct Person {
    uint32_t root = 0, base = 0;               // nodo y grupo de sus piezas
    const PosedSkin* skin = nullptr;
    const Body* body = nullptr;
    Face face;
    Mat4 head;                                 // de la postura de reposo a la escena
    double yaw = 0;                             // giro de la cabeza respecto a la cámara, en grados
    double headPx = 0, away = 1;               // alto de la cabeza en muestras y distancia
    bool features = false, locks = false;      // se dibujan su cara y su pelo
    std::map<std::string, Vec3> joint;
};
std::vector<Person> people_;
std::unordered_map<uint32_t, uint32_t> personOf_;     // grupo -> índice
bool pen() const { return st_.drawing == Drawing::Pen; }
static double rnd(int a, int b) { return hash2(a, b) / 4294967295.0; }
size_t px(int x, int y) const { return size_t(y) * size_t(W_) + size_t(x); }
const Piece& pieceAt(const Band& b, size_t i) const { return pieces_[tris_[b.tri[i]].node]; }
double awayAt(const Band& b, size_t i) const { return b.tri[i] == kNone ? 1e9 : dist(b.depth[i]); }
Pt onScreen(const Vec3& p) const {
    const Vec3 q = camView_.point(p);
    const double k = cam_.ortho ? scale_ : scale_ / std::max(1e-6, -q.z);
    return {W_ * 0.5 + q.x * k, H_ * 0.5 - q.y * k};
}
double awayOf(const Vec3& p) const { return -camView_.point(p).z; }
Color aired(Color k, double away) const {          // niebla y noche, para lo que se pinta encima
    if (!air_) return k;
    double c[3];
    set(c, k);
    veilAt(away, c, 0);
    return {uint8_t(c[0] * 255 + 0.5), uint8_t(c[1] * 255 + 0.5), uint8_t(c[2] * 255 + 0.5)};
}
Color dusk(Color c, bool skin) const {             // el tono de sombra de un color
    if (pen()) return mixed(st_.paper, st_.ink, 0.16);
    return skin ? scaled(c, 0.80, 0.66, 0.66) : scaled(c, 0.62, 0.60, 0.72);
}
bool isHair(const Look& l) const { return l.pattern == Pattern::Hair || l.pattern == Pattern::Curls; }

// ---- Fondo: trazo suelto y menos detalle cuanto más lejos queda de los personajes.
double focus_ = 8;
Color haze_{};
static double ease(double t) { t = std::clamp(t, 0.0, 1.0); return t * t * (3 - 2 * t); }
double farness(double away) const { return cam_.ortho ? 0 : ease((away / focus_ - 1.35) / 3.8); }
// Cuánto se suelta el trazo de una pieza a esa distancia, de 0 a 1.
double looseAt(const Piece& q, double away) const { return q.back <= 0 ? 0 : scene_.loose * std::max(q.back * 0.65, farness(away)); }
// El dibujo de una superficie (ladrillos, tejas, losas) solo se insinúa: a manchas, menos cuanto más lejos.
Color sparse(const Band& b, size_t i, const Piece& q, const Vec3& rest, Color drawn, bool smooth) const {
    const Pattern k = q.look.pattern;
    if (q.back <= 0 || scene_.loose <= 0 || k == Pattern::None || k == Pattern::Water || k == Pattern::Glass || k == Pattern::Light || k == Pattern::Mount || k == Pattern::Bark || k == Pattern::Leaves || k == Pattern::Bloom || k == Pattern::Fruit || k == Pattern::Rock || isPrint(k) || q.look.paint.body || q.look.hide) return drawn;
    const double away = dist(b.depth[i]), less = scene_.loose * (0.45 * q.back + 0.85 * farness(away)), size = std::max(0.9, away * 0.075);
    // La mancha acaba a lo largo de las piezas, no las corta por cualquier sitio.
    Vec3 on = rest;
    if (k == Pattern::Brick || k == Pattern::Stone || k == Pattern::Tile || k == Pattern::Glazed) {
        const double wide = (k == Pattern::Stone ? 0.7 : 0.25) * q.look.size, tall = (k == Pattern::Brick ? 0.15 : k == Pattern::Stone ? 0.42 : 0.25) * q.look.size;
        on = {std::floor(rest.x / wide) * wide, std::floor(rest.y / wide) * wide, std::floor(rest.z / tall) * tall};
    }
    const Vec3 p = q.toLocal.rigidInverse().point(on) * (1 / size);
    const double v = noise3(p) + 0.35 * noise3(p * 2.7 + Vec3{7, 3, 1}), show = std::clamp((v - (less * 1.25 - 0.55)) * 7, 0.0, 1.0);
    // Lo liso, del tono medio del dibujo: así no se nota dónde empieza la mancha.
    const double mean = k == Pattern::Tile ? 0.92 : k == Pattern::Cobble ? 0.93 : k == Pattern::Wood || k == Pattern::Parquet ? 0.96 : k == Pattern::Stone ? 0.985 : 1;
    const Color calm = k == Pattern::Brick ? mixed(q.look.color, {205, 198, 186}, 0.14) : scaled(q.look.color, mean, mean, mean);
    return mixed(calm, drawn, smooth ? show : show >= 0.5 ? 1 : 0);
}
Color hazed(Color k, const Piece& q, double away) const {       // el aire aclara lo lejano
    const double t = q.back <= 0 ? 0 : 0.27 * scene_.loose * farness(away);
    return t <= 0.01 ? k : mixed(k, pen() ? st_.paper : haze_, t);
}
void findFocus(const Band& b) {
    double least = 1e9;
    for (const Person& q : people_) if (q.headPx > 0.012 * H_) least = std::min(least, q.away);
    if (least > 1e8) {                               // sin nadie: lo que ocupa el centro
        std::vector<double> all;
        for (int j = 1; j < 24; ++j) for (int i = 1; i < 24; ++i) { const size_t k = px(W_ * (24 + i * 2) / 96, H_ * (24 + j * 2) / 96); if (b.tri[k] != kNone) all.push_back(dist(b.depth[k])); }
        if (!all.empty()) { std::nth_element(all.begin(), all.begin() + long(all.size() / 3), all.end()); least = all[all.size() / 3]; }
    }
    focus_ = std::clamp(least < 1e8 ? least : 8.0, 2.5, 40.0);
    haze_ = mixed(weatherSky(scene_).second, weatherSky(scene_).first, 0.25);
}

void findPeople() {
    camView_ = camWorld_.rigidInverse();
    const std::vector<Mat4> world = scene_.worldMatrices();
    for (size_t k = 0; k < bodies_.size(); ++k) {
        const Node& n = scene_.nodes()[roots_[k]];
        if (!n.body) continue;
        Person q;
        q.root = roots_[k]; q.base = uint32_t(scene_.nodes().size()) * uint32_t(k + 1);
        q.skin = &bodies_[k]; q.body = n.body.get();
        if (n.face) q.face = *n.face;
        const Skin& s = *q.skin->skin;
        bool head = false;
        for (size_t b = 0; b < s.bones.size(); ++b) {
            const Mat4& m = world[q.skin->nodeOf[b]];
            q.joint[s.bones[b].name] = m.translation();
            if (s.bones[b].name == "cabeza") { q.head = m * s.bones[b].inverse; head = true; }
        }
        const Vec3 c = q.head.point(s.face.center);
        q.away = awayOf(c);
        if (!head || (!cam_.ortho && q.away < cam_.nearZ)) { q.headPx = 0; }
        else q.headPx = s.face.unit * scale_ / (cam_.ortho ? 1 : q.away);
        q.features = q.headPx > 26 * ss_;
        const Vec3 to = q.head.rigidInverse().rotate(cam_.ortho ? cam_.pose.rot.rotate({0, 0, 1}) : cam_.pose.pos - c);
        q.yaw = std::fabs(det::atan2(to.x, -to.y)) * 180 / kPi;
        q.locks = q.headPx > 20 * ss_;
        personOf_[q.base] = uint32_t(people_.size());
        people_.push_back(std::move(q));
    }
    for (Piece& p : pieces_) {
        if (!p.look.paint.body) continue;
        const auto it = personOf_.find(p.group);
        if (it != personOf_.end()) p.look.paint.plain = people_[it->second].features;
    }
}

Image runDrawn() {
    if (rs_.sky) rs_.sky->assign(size_t(rs_.width) * size_t(rs_.height), 0);
    findPeople();
    Band b;
    const size_t count = size_t(W_) * size_t(H_);
    b.depth.assign(count, kFar); b.tri.assign(count, kNone); b.nrm.resize(count);
    std::vector<float> shade(count, 0.5f);
    Canvas cv;
    cv.w = W_; cv.h = H_; cv.smooth = !rs_.sky; cv.sky = rs_.sky; cv.rgb.resize(count * 3);
    u_ = std::max(0.05, st_.lineMm * pxPerMm_ / 3.1);
    light2_ = {0.6, -0.8};
    if (!lights_.empty()) { const Vec3 v = camView_.rotate(lights_[0].dir); if (v.x * v.x + v.y * v.y > 1e-6) light2_ = unit(Pt{v.x, -v.y}); }
    const size_t rows = bins_.size();
    const int step = kBand * ss_;
    parallel(rows, [&](size_t k) { stopIf(); fillRows(b, int(k) * step, std::min(H_, int(k + 1) * step), bins_[k]); }, rs_.threads);
    findFocus(b);
    shadeAll(b, shade);
    parallel(rows, [&](size_t k) { stopIf(); flatRows(b, shade, cv, int(k) * step, std::min(H_, int(k + 1) * step)); }, rs_.threads);
    if (pen()) hatch(b, shade, cv);
    stopIf();
    for (const Person& q : people_) if (q.headPx > 14 * ss_) folds(b, cv, q);
    outlines(b, cv);
    stopIf();
    std::vector<const Person*> order;
    for (const Person& q : people_) order.push_back(&q);
    std::stable_sort(order.begin(), order.end(), [](const Person* a, const Person* c) { return a->away > c->away; });
    for (const Person* q : order) { stopIf(); hairAndFace(b, cv, *q); }
    Image im;
    im.width = rs_.width; im.height = rs_.height;
    im.rgb.resize(size_t(im.width) * size_t(im.height) * 3);
    const int s2 = ss_ * ss_;
    parallel(size_t(im.height), [&](size_t row) {
        for (int col = 0; col < im.width; ++col) {
            uint8_t* out = &im.rgb[(row * size_t(im.width) + size_t(col)) * 3];
            for (size_t k = 0; k < 3; ++k) {
                int sum = 0;
                for (int j = 0; j < ss_; ++j) for (int i = 0; i < ss_; ++i) sum += cv.rgb[px(col * ss_ + i, int(row) * ss_ + j) * 3 + k];
                out[k] = uint8_t((sum + s2 / 2) / s2);
            }
            falling(awayAt(b, px(col * ss_ + ss_ / 2, int(row) * ss_ + ss_ / 2)), col, int(row), out);
        }
    }, rs_.threads);
    return im;
}
void fillRows(Band& b, int y0, int y1, const std::vector<uint32_t>& bin) const {
    for (const uint32_t ti : bin) {
        const ScreenTri& t = tris_[ti];
        const int xa = std::max(0, int(std::max(t.x0, -1e8)) - 1), xb = std::min(W_ - 1, int(std::min(t.x1, 1e8)) + 1);
        const int ya = std::max(y0, int(std::max(t.y0, -1e8)) - 1), yb = std::min(y1 - 1, int(std::min(t.y1, 1e8)) + 1);
        for (int y = ya; y <= yb; ++y) {
            const double py = y + 0.5;
            const double e0 = t.b[0] * py + t.c[0], e1 = t.b[1] * py + t.c[1], e2 = t.b[2] * py + t.c[2], dy = t.db * py + t.dc;
            float* depth = &b.depth[px(0, y)];
            uint32_t* tri = &b.tri[px(0, y)];
            for (int x = xa; x <= xb; ++x) {
                const double qx = x + 0.5;
                if (t.a[0] * qx + e0 < 0 || t.a[1] * qx + e1 < 0 || t.a[2] * qx + e2 < 0) continue;
                const float d = float(t.da * qx + dy);
                if (d > depth[x]) { depth[x] = d; tri[x] = ti; }
            }
        }
    }
    for (int y = y0; y < y1; ++y)
        for (int x = 0; x < W_; ++x) {
            const size_t i = px(x, y);
            if (b.tri[i] == kNone) continue;
            const ScreenTri& t = tris_[b.tri[i]];
            Vec3 n;
            for (int k = 0; k < 3; ++k) n = n + t.n[k] * ((t.a[k] * (x + 0.5) + t.b[k] * (y + 0.5) + t.c[k]) * t.q[k]);
            n = normalized(n);
            const Vec3 back = cam_.ortho ? camWorld_.rotate({0, 0, 1}) : -camWorld_.rotate(viewPoint(x + 0.5, y + 0.5, b.depth[i]));
            b.nrm[i] = pieces_[t.node].flat && dot(n, back) < 0 ? -n : n;
        }
}
// Media en una ventana, sin salir de la pieza ni saltar de un brazo al torso.
void calmDown(const Band& b, std::vector<float>& v, int r) const {
    if (r < 1) return;
    const auto line = [&](size_t first, size_t stride, int n) {
        thread_local std::vector<double> sum;
        const auto same = [&](size_t i, size_t j) {
            if (b.tri[i] == kNone || b.tri[j] == kNone) return b.tri[i] == b.tri[j];
            return pieceAt(b, i).surface == pieceAt(b, j).surface && std::fabs(dist(b.depth[i]) - dist(b.depth[j])) < 0.04;
        };
        for (int a = 0; a < n;) {
            int e = a + 1;
            while (e < n && same(first + size_t(e - 1) * stride, first + size_t(e) * stride)) ++e;
            sum.assign(size_t(e - a) + 1, 0);
            for (int k = a; k < e; ++k) sum[size_t(k - a) + 1] = sum[size_t(k - a)] + double(v[first + size_t(k) * stride]);
            for (int k = a; k < e; ++k) {
                const int lo = std::max(a, k - r), hi = std::min(e - 1, k + r);
                v[first + size_t(k) * stride] = float((sum[size_t(hi - a) + 1] - sum[size_t(lo - a)]) / (hi - lo + 1));
            }
            a = e;
        }
    };
    parallel(size_t(H_), [&](size_t y) { line(y * size_t(W_), 1, W_); }, rs_.threads);
    parallel(size_t((W_ + 15) / 16), [&](size_t part) { for (int x = int(part) * 16; x < std::min(W_, int(part + 1) * 16); ++x) line(size_t(x), size_t(W_), H_); }, rs_.threads);
}
// > 0 con luz, < 0 en sombra. La cara se ilumina como un óvalo, para que la sombra sea una mancha limpia.
void shadeAll(const Band& b, std::vector<float>& shade) const {
    if (lights_.empty()) return;
    const Sun& sun = lights_[0];
    const size_t count = shade.size();
    std::vector<float> lit(count, 0.f), cast(count, 0.f);
    parallel(size_t(H_), [&](size_t y) {
        if (y % 16 == 0) stopIf();
        for (int x = 0; x < W_; ++x) {
            const size_t i = px(x, int(y));
            if (b.tri[i] == kNone) continue;
            const ScreenTri& t = tris_[b.tri[i]];
            const Piece& q = pieces_[t.node];
            Vec3 n = b.nrm[i];
            bool front = false;
            if (q.look.paint.body) {
                const auto it = personOf_.find(q.group);
                const Skin::FaceMap& f = *q.look.paint.map;
                const Vec3 r = (restPoint(t, x + 0.5, double(y) + 0.5) - f.center) * (1 / f.unit);
                if (it != personOf_.end() && r.z > -0.56 && std::fabs(r.x) < 0.42) {
                    const Vec3 e = people_[it->second].head.rotate(normalized(Vec3{r.x / 0.36, (r.y - 0.05) / 0.50, r.z * 0.55 + 0.02}));
                    n = normalized(e * 0.72 + n * 0.28);
                    front = r.y < -0.05 && r.z > -0.47;
                }
            }
            double v = (dot(n, sun.dir) - 0.16) * 2.4 + (front ? 0.24 : 0);
            lit[i] = float(std::clamp(v, -0.5, 0.5));
            if (sun.shadows && v > -0.5 && !q.unlit && !front) cast[i] = shadowed(b, i, x + 0.5, double(y) + 0.5, sun) ? 1.f : 0.f;
        }
    }, rs_.threads);
    const int r = std::max(1, int(u_ * 6));
    calmDown(b, lit, r); calmDown(b, lit, r);
    calmDown(b, cast, r); calmDown(b, cast, std::max(1, r / 2));
    for (size_t i = 0; i < count; ++i) shade[i] = std::min(lit[i], 0.5f - cast[i]);
    calmDown(b, shade, std::max(1, r / 3));
    if (rs_.draft) return;
    // Las manchas muy pequeñas sobran: un dibujante no las pondría.
    std::vector<char> seen(count, 0);
    std::vector<uint32_t> todo, all;
    const double least = 60 * u_ * u_ * 6;
    for (size_t s = 0; s < count; ++s) {
        if (seen[s] || b.tri[s] == kNone || !(shade[s] < 0)) continue;
        const uint32_t id = pieceAt(b, s).surface;
        todo.assign(1, uint32_t(s)); all.clear(); seen[s] = 1;
        while (!todo.empty()) {
            const uint32_t i = todo.back();
            todo.pop_back(); all.push_back(i);
            const int x = int(i % uint32_t(W_)), y = int(i / uint32_t(W_));
            const int near4[4][2] = {{x + 1, y}, {x - 1, y}, {x, y + 1}, {x, y - 1}};
            for (const auto& p : near4) {
                if (p[0] < 0 || p[1] < 0 || p[0] >= W_ || p[1] >= H_) continue;
                const size_t j = px(p[0], p[1]);
                if (seen[j] || b.tri[j] == kNone || !(shade[j] < 0) || pieceAt(b, j).surface != id) continue;
                seen[j] = 1; todo.push_back(uint32_t(j));
            }
        }
        // En la ropa, tampoco las manchas aisladas de una axila o un bulto.
        const Piece& on = pieceAt(b, s);
        const auto who = personOf_.find(on.group);
        const double enough = who != personOf_.end() && on.skin && !isHair(on.look) && (!on.look.paint.body || onTrunk(b, s)) ? std::max(least, 0.12 * people_[who->second].headPx * people_[who->second].headPx) : least;
        if (double(all.size()) < enough) for (const uint32_t i : all) shade[i] = 0.05f;
    }
}
void flatRows(const Band& b, const std::vector<float>& shade, Canvas& cv, int y0, int y1) const {
    const double deep = std::clamp(0.35 + 0.65 * sun_, 0.0, 1.0);       // con el cielo cubierto, sombras más suaves
    for (int y = y0; y < y1; ++y)
        for (int x = 0; x < W_; ++x) {
            const size_t i = px(x, y);
            double c[3];
            if (b.tri[i] == kNone) {
                if (pen()) set(c, st_.paper); else sky(x, y, c);
                if (rs_.sky && st_.background && !pen()) (*rs_.sky)[i] = 1;
            } else {
                const ScreenTri& t = tris_[b.tri[i]];
                const Piece& q = pieces_[t.node];
                const Vec3 rest = restPoint(t, x + 0.5, y + 0.5);
                Surface m = surface(b, i, q, rest);
                if (q.look.busy()) m.color = sparse(b, i, q, rest, m.color, cv.smooth);
                if (!pen()) m.color = hazed(m.color, q, dist(b.depth[i]));
                const Color dry = m.color;           // el bolígrafo no tiñe el suelo mojado
                if (air_) ground(b, i, x, y, q, m);
                double own = q.unlit && scene_.lamps ? 1 : 0;
                Color k = m.color;
                if (pen()) {                       // lo que va pintado encima (botones, dibujos, gestos) pasa a tinta
                    const auto luma = [](Color v) { return (v.r * 0.30 + v.g * 0.59 + v.b * 0.11) / 255; };
                    const double less = q.look.busy() ? luma(q.look.color) - luma(dry) : 0;
                    k = mixed(st_.paper, st_.ink, less > 0.16 ? std::min(1.0, std::floor(less * 6) / 4) : 0);
                }
                const double edge = std::clamp(0.5 - double(shade[i]) * 26, 0.0, 1.0);
                if (!q.unlit && edge > 0) k = mixed(k, dusk(k, q.look.paint.body != nullptr), (cv.smooth ? edge : edge >= 0.5 ? 1 : 0) * deep);
                set(c, k);
                if (!pen()) {
                    if (!bulbs_.empty() && !q.unlit) {
                        double lamp[3] = {0, 0, 0}, a[3];
                        lampsAt(camWorld_.point(viewPoint(x + 0.5, y + 0.5, b.depth[i])) + b.nrm[i] * (q.skin ? 0.005 : std::max(q.off, 0.002)), m.normal, q, 1, lamp);
                        const double most = std::max({lamp[0], lamp[1], lamp[2]}), level = std::floor(std::min(most, 1.0) * 3 + 0.35) / 3;
                        for (double& v : lamp) v = most > 0 ? level * std::floor(v / most * 5 + 0.5) / 5 : 0;
                        if (level > 0) {
                            set(a, m.color);
                            own = std::max({lamp[0], lamp[1], lamp[2]});
                            for (int j = 0; j < 3; ++j) c[j] = std::min(1.0, c[j] * (1 - 0.35 * own) + a[j] * lamp[j] * 0.9);
                        }
                    }
                    if (air_) veilAt(dist(b.depth[i]), c, own);
                }
            }
            for (size_t k = 0; k < 3; ++k) cv.rgb[i * 3 + k] = uint8_t(c[k] * 255 + 0.5);
        }
}
// Tramas de bolígrafo: más capas cuanto más oscuro.
void hatch(const Band& b, const std::vector<float>& shade, Canvas& cv) const {
    static const double angle[3] = {0.90, -0.55, 0.35}, limit[3] = {0.56, 0.36, 0.25};
    std::vector<uint8_t> tone(size_t(W_) * size_t(H_), 0);     // capas que lleva cada píxel
    parallel(size_t(H_), [&](size_t y) {
        for (int x = 0; x < W_; ++x) {
            const size_t i = px(x, int(y));
            if (b.tri[i] == kNone) continue;
            const ScreenTri& t = tris_[b.tri[i]];
            const Piece& q = pieces_[t.node];
            if (q.unlit) continue;
            const auto it = personOf_.find(q.group);
            if (isHair(q.look) && (!q.look.keep || q.look.combed) && it != personOf_.end() && people_[it->second].locks) continue;
            Color k = q.look.color;
            if (q.look.busy()) { const Vec3 rest = restPoint(t, x + 0.5, double(y) + 0.5); k = sparse(b, i, q, rest, surface(b, i, q, rest).color, true); }
            const double l = (k.r * 0.30 + k.g * 0.59 + k.b * 0.11) / 255, v = (q.look.paint.body ? 0.80 + 0.2 * l : 0.30 + 0.70 * l) * (shade[i] < 0 ? 0.55 : 1);
            int layers = (v < limit[0]) + (v < limit[1]) + (v < limit[2]);
            if (it == personOf_.end()) {              // el fondo, más ligero, y un hilo de papel alrededor de cada personaje
                if (!cam_.ortho && dist(b.depth[i]) > 7) layers = std::min(layers, 1);
                const int h = std::max(2, int(3.5 * u_)), g = std::max(1, h * 7 / 10);
                const int ring[8][2] = {{h, 0}, {-h, 0}, {0, h}, {0, -h}, {g, g}, {-g, g}, {g, -g}, {-g, -g}};
                for (const auto& o : ring) {
                    const int xx = x + o[0], yy = int(y) + o[1];
                    if (xx < 0 || yy < 0 || xx >= W_ || yy >= H_) continue;
                    const size_t j = px(xx, yy);
                    if (b.tri[j] != kNone && b.depth[j] > b.depth[i] && personOf_.count(pieceAt(b, j).group)) { layers = 0; break; }
                }
            }
            tone[i] = uint8_t(layers);
        }
    }, rs_.threads);
    const double far_ = std::sqrt(double(W_) * W_ + double(H_) * H_) / 2;
    const Color ink = st_.ink;
    for (int l = 0; l < 3; ++l) {
        const auto [sa, ca] = det::sincos(angle[l]);
        const double step = (l == 0 ? 6.2 : 7.0) * u_, walk = std::max(1.0, 1.5 * u_);
        const int n = int(far_ / step) + 1;
        for (int k = -n; k <= n; ++k) {
            if ((k & 15) == 0) stopIf();
            Path2 run;
            uint32_t id = 0;
            bool person = false;
            double pale = 0;                          // lo lejano, más tenue
            int part = 0;
            const auto flush = [&] {
                const size_t most = size_t(18 + 12 * rnd(k * 7 + part, l));
                for (size_t a = 0; a + 3 < run.size(); a += most + 1) {
                    const Path2 p(run.begin() + long(a), run.begin() + long(std::min(run.size(), a + most + 2)));
                    if (p.size() > 2) cv.stroke(p, taper(p.size(), 1.5 * u_, 0.15, 0.6), ink, person ? 0.85 : 0.60 - 0.28 * pale);
                }
                run.clear(); ++part;
            };
            const double off = k * step + (rnd(k, l + 9) - 0.5) * step * 0.35;
            for (double t = -far_; t < far_; t += walk) {
                const double w = off + 5 * u_ * det::sin(t / (150 * u_) + k * 0.05), x = W_ * 0.5 + t * ca - w * sa, y = H_ * 0.5 + t * sa + w * ca;
                if (x < 0 || y < 0 || x >= W_ || y >= H_) { flush(); continue; }
                const size_t i = px(int(x), int(y));
                if (tone[i] <= l) { flush(); continue; }
                const uint32_t s = pieceAt(b, i).surface;
                if (s != id) { flush(); id = s; person = personOf_.count(pieceAt(b, i).group) > 0; pale = scene_.loose * farness(dist(b.depth[i])); }
                run.push_back({x, y});
            }
            flush();
        }
    }
}
// Contornos: los bordes entre píxeles se encadenan, se suavizan y se trazan con el
// pincel, más gruesos por fuera y del lado de la sombra.
// 1 si una persona mira de frente, 0 desde los 20 grados.
double faceOn(uint32_t group) const { const auto it = personOf_.find(group); return it == personOf_.end() ? 0 : std::clamp((20 - people_[it->second].yaw) / 6, 0.0, 1.0); }
bool onFace(const Band& b, size_t i) const {
    const Look& k = pieceAt(b, i).look;
    const auto it = personOf_.find(pieceAt(b, i).group);
    if (it == personOf_.end()) return false;
    const Person& P = people_[it->second];
    const Skin::FaceMap& F = P.skin->skin->face;
    const Vec3 p = P.head.rigidInverse().point(camWorld_.point(viewPoint(double(i % size_t(W_)) + 0.5, double(i / size_t(W_)) + 0.5, b.depth[i])));
    const Vec3 q = (p - F.center) * (1 / F.unit);
    return k.paint.body && std::fabs(q.x) < 0.24 && q.y < -0.18 && q.z > -0.40 && q.z < 0.30;
}
bool onTrunk(const Band& b, size_t i) const {
    const auto it = personOf_.find(pieceAt(b, i).group);
    if (it == personOf_.end()) return false;
    const Person& P = people_[it->second];
    const auto hip = P.joint.find("cadera"), neck = P.joint.find("cuello"), l = P.joint.find("brazo_izq"), r = P.joint.find("brazo_der");
    if (hip == P.joint.end() || neck == P.joint.end() || l == P.joint.end() || r == P.joint.end()) return false;
    const Vec3 p = camWorld_.point(viewPoint(double(i % size_t(W_)) + 0.5, double(i / size_t(W_)) + 0.5, b.depth[i])), up = neck->second - hip->second, side = normalized(r->second - l->second);
    const double t = dot(p - hip->second, up) / std::max(1e-9, dot(up, up));
    return t > 0 && t < 1 && std::fabs(dot(p - hip->second - up * t, side)) < 0.44 * length(r->second - l->second);
}
void outlines(const Band& b, Canvas& cv) const {
    if (st_.lineMm <= 0) return;
    struct Crack { uint32_t a, b; float ox, oy, away, weight, loose; uint8_t outer; bool used; };
    std::vector<std::vector<Crack>> found(size_t((H_ + 63) / 64));
    const uint32_t vw = uint32_t(W_) + 1;
    parallel(found.size(), [&](size_t part) {
        stopIf();
        const auto test = [&](int x, int y, int xx, int yy) {
            const size_t i = px(x, y), j = px(xx, yy);
            if (b.tri[i] == b.tri[j]) return;
            double weight = 1;
            if (!edgeBetween(b, i, j, x, y, xx, yy, true, weight)) return;
            const bool nearer = b.depth[i] >= b.depth[j];
            const size_t f = nearer ? i : j, k = nearer ? j : i;
            const Piece& q = pieceAt(b, f);
            if (!q.inked) return;
            const Piece* r = b.tri[k] == kNone ? nullptr : &pieceAt(b, k);
            // El pelo se dibuja después, mechón a mechón.
            const auto locked = [&](const Piece& p) { const auto it = personOf_.find(p.group); return isHair(p.look) && !p.look.keep && it != personOf_.end() && people_[it->second].locks; };
            if (locked(q) && r && r->surface == q.surface) return;
            const bool own = r && q.group == r->group && q.group != kNone;
            const double jump = r ? std::fabs(dist(b.depth[i]) - dist(b.depth[j])) : 1e9;
            // Dentro de la cara solo cuenta lo que tapa a otra cosa; los rasgos los pone el pincel.
            if (own && jump < 0.007 + 0.02 * faceOn(q.group) && q.look.paint.body && q.surface == r->surface && q.look.paint.plain && r->look.paint.plain && onFace(b, f) && onFace(b, k)) return;
            // Y en el pecho y la espalda desnudos: los músculos los pone el pincel.
            if (own && jump < 0.012 && q.look.paint.body && q.surface == r->surface && onTrunk(b, f) && onTrunk(b, k)) return;
            const uint8_t outer = !r || (own ? jump > 0.03 && q.outline != r->outline : q.outline != r->outline);
            const uint32_t v = uint32_t(yy) * vw + uint32_t(xx);
            const double sx = xx - x, sy = yy - y, s = nearer ? 1 : -1;
            found[part].push_back({v, v + (xx > x ? vw : 1), float(sx * s), float(sy * s), float(dist(b.depth[f])), float(weight), float(r ? std::min(looseAt(q, dist(b.depth[f])), r->back <= 0 && q.group == r->group ? 0.0 : 1.0) : looseAt(q, dist(b.depth[f]))), outer, false});
        };
        for (int y = int(part) * 64; y < std::min(H_, int(part + 1) * 64); ++y)
            for (int x = 0; x < W_; ++x) { if (x) test(x - 1, y, x, y); if (y) test(x, y - 1, x, y); }
    }, rs_.threads);
    std::vector<Crack> cracks;
    for (auto& f : found) { cracks.insert(cracks.end(), f.begin(), f.end()); f.clear(); f.shrink_to_fit(); }
    std::vector<std::pair<uint32_t, uint32_t>> at;                  // esquina, borde
    at.reserve(cracks.size() * 2);
    for (uint32_t i = 0; i < cracks.size(); ++i) { at.push_back({cracks[i].a, i}); at.push_back({cracks[i].b, i}); }
    std::sort(at.begin(), at.end());
    const auto around = [&](uint32_t v) {
        const auto lo = std::lower_bound(at.begin(), at.end(), std::make_pair(v, 0u));
        auto hi = lo;
        while (hi != at.end() && hi->first == v) ++hi;
        return std::make_pair(lo, hi);
    };
    const auto spot = [&](uint32_t v) { return Pt{double(v % vw), double(v / vw)}; };
    struct Chain { Path2 p, out; double away = 0, weight = 0, loose = 0; size_t outer = 0, n = 0; bool closed = false; uint32_t from = 0, to = 0; };
    const auto walk = [&](uint32_t v, uint32_t c) {
        Chain q;
        q.from = v;
        q.p.push_back(spot(v));
        while (true) {
            Crack& k = cracks[c];
            k.used = true;
            q.out.push_back({double(k.ox), double(k.oy)});
            q.outer += k.outer; ++q.n; q.away += double(k.away); q.weight += double(k.weight); q.loose += double(k.loose);
            v = k.a == v ? k.b : k.a;
            q.p.push_back(spot(v));
            const auto [lo, hi] = around(v);
            if (hi - lo != 2) break;
            const uint32_t next = cracks[lo->second].used ? (lo + 1)->second : lo->second;
            if (cracks[next].used) break;
            c = next;
        }
        q.out.push_back(q.out.back());
        q.to = v;
        return q;
    };
    std::vector<Chain> chains;
    for (size_t i = 0; i < at.size();) {
        size_t e = i;
        while (e < at.size() && at[e].first == at[i].first) ++e;
        if (e - i != 2) for (size_t k = i; k < e; ++k) if (!cracks[at[k].second].used) chains.push_back(walk(at[i].first, at[k].second));
        i = e;
    }
    for (uint32_t i = 0; i < cracks.size(); ++i) if (!cracks[i].used) { chains.push_back(walk(cracks[i].a, i)); chains.back().closed = true; }
    // En cada bifurcación siguen juntos los dos tramos que van más derechos.
    using End = std::pair<int, int>;
    std::vector<std::pair<uint32_t, End>> ends;
    for (size_t i = 0; i < chains.size(); ++i) if (!chains[i].closed) { ends.push_back({chains[i].from, {int(i), 0}}); ends.push_back({chains[i].to, {int(i), 1}}); }
    std::sort(ends.begin(), ends.end());
    std::vector<std::array<End, 2>> link(chains.size(), {End{-1, 0}, End{-1, 0}});
    const auto heading = [&](End e) {
        const Path2& p = chains[size_t(e.first)].p;
        const size_t n = p.size(), k = std::min(n - 1, size_t(10 * u_) + 4);
        return e.second ? unit(p[n - 1 - k] - p[n - 1]) : unit(p[k] - p[0]);
    };
    for (size_t i = 0; i < ends.size();) {
        size_t e = i;
        while (e < ends.size() && ends[e].first == ends[i].first) ++e;
        double best = -0.55;
        size_t A = 0, B = 0;
        for (size_t p = i; p < e; ++p) for (size_t q = p + 1; q < e; ++q) {
            if (ends[p].second.first == ends[q].second.first) continue;
            const Chain &one = chains[size_t(ends[p].second.first)], &two = chains[size_t(ends[q].second.first)];
            if ((one.loose > 0.02 * double(one.n)) != (two.loose > 0.02 * double(two.n))) continue;      // un personaje y el fondo no comparten trazo
            const double d = dot(heading(ends[p].second), heading(ends[q].second));
            if (d < best) { best = d; A = p; B = q; }
        }
        if (B) {
            const End x = ends[A].second, y = ends[B].second;
            link[size_t(x.first)][size_t(x.second)] = y;
            link[size_t(y.first)][size_t(y.second)] = x;
        }
        i = e;
    }
    std::vector<char> done(chains.size(), 0);
    for (int pass = 0; pass < 2; ++pass)
        for (size_t i = 0; i < chains.size(); ++i) {
            if (done[i]) continue;
            if (chains[i].closed) { done[i] = 1; trace(cv, chains[i].p, chains[i].out, true, chains[i].outer * 2 > chains[i].n, chains[i].away / double(chains[i].n), chains[i].weight / double(chains[i].n), chains[i].loose / double(chains[i].n)); continue; }
            int s = link[i][0].first < 0 ? 0 : link[i][1].first < 0 ? 1 : -1;
            if (s < 0) { if (!pass) continue; s = 0; }
            Path2 p, out;
            size_t outer = 0, n = 0;
            double away = 0, weight = 0, loose = 0;
            for (int c = int(i), e = s; c >= 0 && !done[size_t(c)];) {
                Chain& k = chains[size_t(c)];
                done[size_t(c)] = 1;
                if (e == 1) { std::reverse(k.p.begin(), k.p.end()); std::reverse(k.out.begin(), k.out.end()); }
                outer += k.outer; n += k.n; away += k.away; weight += k.weight; loose += k.loose;
                const long from = p.empty() ? 0 : 1;
                p.insert(p.end(), k.p.begin() + from, k.p.end());
                out.insert(out.end(), k.out.begin() + from, k.out.end());
                const End next = link[size_t(c)][size_t(1 - e)];
                c = next.first; e = next.second;
            }
            trace(cv, p, out, false, outer * 2 > n, away / double(n), weight / double(n), loose / double(n));
        }
}
void trace(Canvas& cv, Path2& p, Path2& out, bool closed, bool outer, double away, double weight, double loose) const {
    if (loose > 0.02) return sketch(cv, p, out, closed, outer, away, weight, loose);
    const long n = long(p.size());
    if (double(n) < std::max(3.0, (outer ? 8 : 16) * u_)) return;
    const auto calm = [&](Path2& v, long r, bool keep) {
        std::vector<double> w(size_t(r) + 1);
        for (long k = 0; k <= r; ++k) { const double t = 1 - double(k * k) / double((r + 1) * (r + 1)); w[size_t(k)] = t * t; }
        Path2 q(v.size());
        for (long i = 0; i < n; ++i) {
            const long rr = closed || !keep ? r : std::min(r, std::min(i, n - 1 - i));
            Pt s;
            double sum = 0;
            for (long k = -rr; k <= rr; ++k) {
                long j = i + k;
                if (closed) j = ((j % (n - 1)) + (n - 1)) % (n - 1); else j = std::clamp(j, 0L, n - 1);
                const double g = w[size_t(k < 0 ? -k : k)];
                s = s + v[size_t(j)] * g; sum += g;
            }
            q[size_t(i)] = s * (1 / sum);
        }
        v = std::move(q);
    };
    const long r = std::max(2L, long(4 * u_));
    calm(p, r, true); calm(p, r, true); calm(out, r * 2, false);
    Path2 q;
    std::vector<double> w;
    const double base = (outer ? 3.1 : 1.9) * u_ * std::min(1.0, 0.4 + 0.6 * weight), far_ = std::clamp(12 / std::max(away, 0.1), 0.45, 1.0);   // lo lejano, más fino
    const long step = std::max(1L, long(u_));
    for (long i = 0; i < n; i = i == n - 1 ? n : std::min(n - 1, i + step)) {
        const double d = -dot(unit(out[size_t(i)]), light2_);
        double v = base * (cam_.ortho ? 1 : far_) * std::max(0.34, 0.95 + (outer ? 0.62 : 0.35) * d) * (1 + 0.14 * smoothNoise(double(i) / (38 * u_), p[0].x * 0.13 / u_));
        if (!closed) v *= 0.12 + 0.88 * pow34(std::min(1.0, double(std::min(i, n - 1 - i)) / (outer ? 22 * u_ : std::min(30 * u_, double(n) * 0.45))));
        q.push_back(p[size_t(i)]);
        w.push_back(std::max(v, 0.35 * ss_));
    }
    cv.stroke(q, w, aired(st_.ink, away));
}
// Trazo suelto para el fondo: cada lado, de un golpe; las esquinas se pasan un poco y las líneas largas se interrumpen.
void sketch(Canvas& cv, const Path2& p, const Path2& out, bool closed, bool outer, double away, double weight, double loose) const {
    const long n = long(p.size());
    const double f = farness(away) * scene_.loose;
    if (double(n) < std::max(3.0, (outer ? 9 + 14 * f : 16 + 40 * f) * u_)) return;
    // Esquinas: donde la dirección cambia de verdad.
    const long r = std::max(3L, long(7 * u_));
    const auto at = [&](long i) { return closed ? p[size_t(((i % (n - 1)) + (n - 1)) % (n - 1))] : p[size_t(std::clamp(i, 0L, n - 1))]; };
    std::vector<double> bend(size_t(n), 1);
    for (long i = 0; i < n; ++i) if (closed || (i >= r && i < n - r)) bend[size_t(i)] = dot(unit(at(i) - at(i - r)), unit(at(i + r) - at(i)));
    std::vector<long> cut;
    for (long i = 0; i < n - (closed ? 1 : 0); ++i) {
        if (bend[size_t(i)] > 0.80) continue;
        bool least = true;
        for (long k = 1; k <= r && least; ++k) {
            const long a = closed ? ((i - k) % (n - 1) + n - 1) % (n - 1) : std::max(0L, i - k), c = closed ? (i + k) % (n - 1) : std::min(n - 1, i + k);
            least = bend[size_t(i)] < bend[size_t(a)] && bend[size_t(i)] <= bend[size_t(c)];
        }
        if (least) cut.push_back(i);
    }
    struct Side { long a, b; bool ca, cb; };
    std::vector<Side> sides;
    if (cut.empty()) sides.push_back({0, n - 1, false, false});
    else if (closed) for (size_t k = 0; k < cut.size(); ++k) sides.push_back({cut[k], k + 1 < cut.size() ? cut[k + 1] : cut[0] + n - 1, true, true});
    else {
        sides.push_back({0, cut[0], false, true});
        for (size_t k = 0; k + 1 < cut.size(); ++k) sides.push_back({cut[k], cut[k + 1], true, true});
        sides.push_back({cut.back(), n - 1, true, false});
    }
    const double base = (outer ? 2.7 : 1.7) * u_ * std::min(1.0, 0.4 + 0.6 * weight) * (cam_.ortho ? 1 : std::clamp(12 / std::max(away, 0.1), 0.45, 1.0));
    Color ink = aired(st_.ink, away);
    if (f > 0) ink = mixed(ink, pen() ? st_.paper : haze_, 0.45 * f);
    for (const Side& s : sides) {
        const long len = s.b - s.a;
        if (double(len) < 5 * u_) continue;
        const int seed = int(at(s.a).x / (3 * u_)) * 31 + int(at(s.b).y / (3 * u_)) * 7 + int(len);
        // Suavizado; si es casi recta, recta.
        const long step = std::max(1L, long(2.5 * u_)), near_ = std::max(2L, long(5 * u_));
        Path2 q;
        std::vector<double> lit;
        double off = 0;
        const Pt A = at(s.a), B = at(s.b), dir = unit(B - A), side{-dir.y, dir.x};
        for (long i = s.a;; i = std::min(s.b, i + step)) {
            Pt m;
            const long rr = closed && cut.empty() ? near_ : std::min(near_, std::min(i - s.a, s.b - i));
            for (long k = -rr; k <= rr; ++k) m = m + at(i + k);
            q.push_back(m * (1 / double(2 * rr + 1)));
            Pt o;                                    // hacia fuera, promediado: píxel a píxel daría dientes
            for (long k = -3 * near_; k <= 3 * near_; ++k) { const long j = std::clamp(i + k, s.a, s.b); o = o + out[size_t(closed ? j % (n - 1) : j)]; }
            lit.push_back(-dot(unit(o), light2_));
            off = std::max(off, std::fabs(dot(q.back() - A, side)));
            if (i == s.b) break;
        }
        const double run = length(B - A);
        const bool straight = run > 8 * u_ && off < std::max(1.6 * u_, 0.012 * run);
        if (straight) for (size_t k = 0; k < q.size(); ++k) q[k] = A + (B - A) * (double(k) / double(q.size() - 1));
        if (q.size() < 2) continue;
        // El pulso: una comba lenta y un temblor pequeño.
        const double sway = (straight ? std::min(1.5 * u_ + 0.006 * run, 5 * u_) : 1.3 * u_) * loose, shake = 0.55 * u_ * loose, tilt = (rnd(seed, 3) - 0.5) * 2;
        Path2 w = q;
        for (size_t k = 0; k < q.size(); ++k) {
            const double t = double(k) / double(q.size() - 1), d = double(k) * double(step) / u_;
            const Pt g = unit(q[std::min(k + 1, q.size() - 1)] - q[k ? k - 1 : 0]);
            const double hold = closed && cut.empty() ? 4 * t * (1 - t) : 1;
            w[k] = q[k] + Pt{-g.y, g.x} * (hold * (sway * (4 * t * (1 - t) * tilt * 0.6 + smoothNoise(d / 75, seed * 0.37)) + shake * smoothNoise(d / 13, seed * 0.71)));
        }
        if (straight || run > 14 * u_) {              // se pasa de la esquina
            const double most = std::min(9 * u_, run * 0.12) * loose;
            if (s.ca) { w.insert(w.begin(), w[0] - unit(w[1] - w[0]) * (most * (0.35 + rnd(seed, 5)))); lit.insert(lit.begin(), lit.front()); }
            if (s.cb) { w.push_back(w.back() + unit(w.back() - w[w.size() - 2]) * (most * (0.35 + rnd(seed, 6)))); lit.push_back(lit.back()); }
        }
        std::vector<double> wide(w.size());
        for (size_t k = 0; k < w.size(); ++k) {
            const double t = double(std::min(k, w.size() - 1 - k)) * double(step) / u_;
            wide[k] = std::max(base * std::max(0.34, 0.95 + (outer ? 0.55 : 0.3) * lit[k]) * (1 + 0.28 * smoothNoise(double(k) * double(step) / (46 * u_), seed * 0.13)) * (0.30 + 0.70 * pow34(std::min(1.0, t / 16))), 0.35 * ss_);
        }
        // En las largas se levanta el lápiz de vez en cuando.
        size_t from = 0;
        const double every = (190 - 90 * f) * u_ / double(step);
        int gap = 0;
        while (from + 1 < w.size()) {
            size_t to = w.size();
            const double next = double(from) + every * (0.6 + 1.1 * rnd(seed + gap, 8));
            const size_t hole = std::max<size_t>(1, size_t((3 + 9 * rnd(seed + gap, 9)) * loose * u_ / double(step) + 0.5));
            if (next + double(hole) + 12 * u_ / double(step) < double(w.size())) to = size_t(next);
            const Path2 part(w.begin() + long(from), w.begin() + long(to));
            std::vector<double> pw(wide.begin() + long(from), wide.begin() + long(to));
            if (from) for (size_t k = 0; k < std::min<size_t>(4, pw.size()); ++k) pw[k] *= 0.4 + 0.15 * double(k);
            if (to < w.size()) for (size_t k = 0; k < std::min<size_t>(4, pw.size()); ++k) pw[pw.size() - 1 - k] *= 0.4 + 0.15 * double(k);
            cv.stroke(part, pw, ink);
            from = to == w.size() ? to : to + hole;
            ++gap;
        }
    }
}
// ---- Cara
static double sat(double v) { return std::clamp(v, 0.0, 1.0); }
struct FaceTri { Vec3 r[3], p[3]; };
void hairAndFace(const Band& b, Canvas& cv, const Person& q) const {
    if (q.headPx <= 0) return;
    if (q.headPx > 14 * ss_) trunk(b, cv, q);
    std::vector<Lock> locks;
    if (q.locks) growHair(q, locks);
    if (!locks.empty()) uncover(b, q, locks);
    if (!locks.empty()) hairShadow(b, cv, q, locks);
    if (q.features) features(b, cv, q);
    if (!locks.empty()) drawLocks(b, cv, q, locks);
}
// ---- Tronco desnudo: pectorales, abdomen, clavículas y espalda, con líneas que siguen la piel.
void trunk(const Band& b, Canvas& cv, const Person& P) const {
    const Skin& s = *P.skin->skin;
    const Skin::Trunk& T = s.trunk;
    if (s.layers.empty() || !s.layers[0].tris || T.chestW <= 0) return;
    std::vector<FaceTri> sides[2];                                  // 0 delante, 1 detrás
    for (size_t t = s.layers[0].firstTri; t < s.layers[0].firstTri + s.layers[0].tris; ++t) {
        const std::string& n = s.bones[s.owner[t]].name;
        if (n != "torso" && n != "cadera" && n != "cuello" && n != "brazo_izq" && n != "brazo_der") continue;
        FaceTri q;
        for (size_t k = 0; k < 3; ++k) { const uint32_t v = s.idx[t * 3 + k]; q.r[k] = s.pos[v]; q.p[k] = P.skin->pos[v]; }
        if (std::fabs(q.r[0].x) > T.chestW * 1.05 || q.r[0].z < T.hipZ - 0.05 || q.r[0].z > T.shoulderZ + 0.10) continue;
        const Vec3 m = cross(q.r[1] - q.r[0], q.r[2] - q.r[0]);
        if (std::fabs(m.y) > 1e-12) sides[dot(m, s.nrm[s.idx[t * 3]]) * m.y > 0 ? 1 : 0].push_back(q);
    }
    const auto mine = [&](int x, int y) { const size_t i = px(x, y); if (b.tri[i] == kNone) return false; const Piece& q = pieceAt(b, i); return q.look.paint.body && q.group == P.base; };
    const Clip2 clip = mine;
    const auto find = [&](Pt at, bool back, Pt& out) {
        double best = 1e9;
        Vec3 p;
        for (const FaceTri& t : sides[back]) {
            const Vec3 &a = t.r[0], &e = t.r[1], &c = t.r[2];
            const double d = (e.x - a.x) * (c.z - a.z) - (e.z - a.z) * (c.x - a.x);
            if (std::fabs(d) < 1e-14) continue;
            const double u = ((at.x - a.x) * (c.z - a.z) - (at.y - a.z) * (c.x - a.x)) / d, v = ((e.x - a.x) * (at.y - a.z) - (e.z - a.z) * (at.x - a.x)) / d;
            if (u < -1e-6 || v < -1e-6 || u + v > 1 + 1e-6) continue;
            const double y = (back ? -1 : 1) * (a.y + (e.y - a.y) * u + (c.y - a.y) * v);
            if (y < best) { best = y; p = t.p[0] * (1 - u - v) + t.p[1] * u + t.p[2] * v; }
        }
        if (best > 1e8) return false;
        out = onScreen(p);
        const int x = int(out.x), y = int(out.y);
        return x >= 0 && y >= 0 && x < W_ && y < H_ && mine(x, y) && awayOf(p) < awayAt(b, px(x, y)) + 0.012;
    };
    const auto curve = [&](const Path2& q, bool back, Path2& out) {
        Path2 run;
        out.clear();
        const Path2 fine = curveThrough(q, 5);
        for (const Pt& k : fine) {
            Pt at;
            const bool ok = find(k, back, at);
            if (ok && (run.empty() || length(at - run.back()) < 0.10 * P.headPx)) run.push_back(at);
            else { if (run.size() > out.size()) out = run; run.clear(); if (ok) run.push_back(at); }
        }
        if (run.size() > out.size()) out = run;
        return out.size() > 3 && out.size() * 10 > fine.size() * 3;
    };
    const double line = std::max(P.headPx * 0.0105, 0.45 * ss_), W = T.chestW, zr = T.ribZ, zw = T.waistZ, span = T.shoulderZ - T.hipZ, m = T.muscle, def = T.defined;
    const Color flesh = P.body->color("piel"), ink = aired(st_.ink, P.away), soft = pen() ? ink : aired(scaled(flesh, 0.52, 0.40, 0.38), P.away), shadow = aired(dusk(pen() ? st_.paper : flesh, true), P.away);
    const auto mark = [&](const Path2& q, double w, Color c, double in = 0.4, double out = 0.5, bool back = false) { Path2 l; if (curve(q, back, l)) cv.stroke(l, taper(l.size(), std::max(w * line, 0.4 * ss_), in, out), c, 1, clip); };
    const auto both = [&](const Path2& q, double w, Color c, double in = 0.4, double out = 0.5, bool back = false) { for (const int g : {1, -1}) { Path2 f = q; for (Pt& k : f) k.x *= g; mark(f, w, c, in, out, back); } };
    const bool fine = P.headPx > 40 * ss_ && !rs_.draft;
    // Clavículas y ombligo.
    both({{W * 0.13, T.shoulderZ - span * 0.030}, {W * 0.36, T.shoulderZ - span * 0.012}, {W * 0.62, T.shoulderZ + span * 0.006}}, 0.8 + 0.5 * m, soft, 0.15, 0.7);
    mark({{0, zw - span * 0.055}, {0.002, zw - span * 0.072}, {0, zw - span * 0.088}}, 1.5, ink, 0.4, 0.3);
    if (T.man && T.adult) {
        for (const int g : {1, -1}) {
            // Borde de abajo del pectoral: sube hacia la axila, con una sombra debajo.
            const Path2 edge = {{g * W * 0.08, zr - span * 0.030}, {g * W * 0.28, zr - span * 0.078}, {g * W * 0.56, zr - span * 0.066}, {g * W * 0.78, zr - span * 0.005}, {g * W * 0.88, zr + span * 0.060}};
            Path2 low = edge, a, c;
            const double drop[] = {0.004, 0.030, 0.034, 0.024, 0.004};
            for (size_t i = 0; i < low.size(); ++i) low[i].y -= span * drop[i] * (0.4 + 0.8 * m);
            if (curve(edge, false, a) && curve(low, false, c)) { a.insert(a.end(), c.rbegin(), c.rend()); cv.fill({a}, shadow, 1, clip); }
            mark(edge, 0.9 + 0.8 * m, m > 0.2 ? ink : soft, 0.30, 0.45);
            Path2 spot, at;                                         // pezón
            for (int i = 0; i < 16; ++i) { const auto [sn, cs] = det::sincos(2 * kPi * i / 16); spot.push_back({g * T.nipple.x + 0.0125 * s.unit * cs, T.nipple.z + 0.0095 * s.unit * sn}); }
            for (const Pt& k : spot) { Pt p; if (find(k, false, p)) at.push_back(p); }
            if (at.size() > 11) {
                cv.fill({at}, pen() ? aired(mixed(st_.paper, st_.ink, 0.35), P.away) : aired(scaled(flesh, 0.78, 0.60, 0.58), P.away), 1, clip);
                if (fine) mark({{g * T.nipple.x - 0.006 * s.unit, T.nipple.z - 0.004 * s.unit}, {g * T.nipple.x, T.nipple.z - 0.007 * s.unit}, {g * T.nipple.x + 0.006 * s.unit, T.nipple.z - 0.004 * s.unit}}, 0.8, soft);
            }
        }
        if (m > 0.2) mark({{0, zr + span * 0.150}, {0, zr + span * 0.060}, {0, zr - span * 0.040}}, 0.6 + 0.6 * m, soft, 0.6, 0.3);        // esternón
    }
    if (def > 0.12 && T.adult) {                                    // abdomen
        mark({{0, zr - span * 0.100}, {0, zw + span * 0.110}, {0, zw - span * 0.030}}, 0.7 + 0.6 * def, soft, 0.3, 0.4);
        if (def > 0.35 && fine) {
            const double x = T.waistW;
            for (int i = 0; i < 3; ++i) { const double z = zw + span * (0.165 - 0.112 * i - 0.056); both({{x * 0.05, z + span * 0.004}, {x * 0.24, z}, {x * 0.41, z + span * 0.012}}, 0.5 + 0.7 * def, soft, 0.2, 0.6); }
            both({{x * 0.52, zr - span * 0.120}, {x * 0.47, zw + span * 0.080}, {x * 0.50, zw - span * 0.050}, {x * 0.36, zw - span * 0.190}}, 0.6 + 0.7 * def, soft, 0.5, 0.6);
        }
        if (def > 0.55 && fine) for (int i = 0; i < 3; ++i) { const double z = zr - span * (0.060 + 0.062 * i), x = W * (0.80 - 0.06 * i); both({{x, z + span * 0.012}, {x - W * 0.09, z - span * 0.006}, {x - W * 0.15, z - span * 0.030}}, 0.9, soft, 0.2, 0.7); }
    }
    if (T.adult || m > 0.4) both({{T.waistW * 0.86, zw - span * 0.150}, {T.hipW * 0.62, zw - span * 0.260}, {T.hipW * 0.36, T.hipZ + span * 0.030}}, 0.6 + 0.6 * def, soft, 0.3, 0.7);      // ingle
    // Espalda: columna y omóplatos.
    mark({{0, zr + span * 0.200}, {0, zr - span * 0.060}, {0, zw - span * 0.060}}, 0.9 + 0.7 * m, soft, 0.4, 0.4, true);
    both({{W * 0.24, zr + span * 0.170}, {W * 0.30, zr + span * 0.040}, {W * 0.44, zr - span * 0.030}, {W * 0.66, zr + span * 0.010}}, 0.8 + 0.7 * m, soft, 0.5, 0.5, true);
    if (def > 0.4 && fine) both({{W * 0.86, zr - span * 0.020}, {W * 0.62, zr - span * 0.170}, {W * 0.26, zw + span * 0.020}}, 0.8, soft, 0.4, 0.7, true);     // dorsal
}
void features(const Band& b, Canvas& cv, const Person& P) const {
    const Skin& s = *P.skin->skin;
    const Skin::FaceMap& F = s.face;
    const Body& body = *P.body;
    const Face& face = P.face;
    std::vector<FaceTri> tris;
    for (size_t t = s.layers[0].firstTri; t < s.layers[0].firstTri + s.layers[0].tris; ++t) {
        if (s.bones[s.owner[t]].name != "cabeza") continue;
        FaceTri q;
        bool front = true;
        for (size_t k = 0; k < 3; ++k) { const uint32_t v = s.idx[t * 3 + k]; q.r[k] = (s.pos[v] - F.center) * (1 / F.unit); q.p[k] = P.skin->pos[v]; front &= q.r[k].y < 0.02; }
        if (front) tris.push_back(q);
    }
    const auto mine = [&](int x, int y) { const size_t i = px(x, y); if (b.tri[i] == kNone) return false; const Piece& q = pieceAt(b, i); return q.look.paint.body && q.group == P.base; };
    const Clip2 skinOnly = mine;
    // De perfil, los rasgos del lado visible se adelantan hacia la sien, como hace un dibujante.
    const Vec3 to = P.head.rigidInverse().rotate(cam_.ortho ? cam_.pose.rot.rotate({0, 0, 1}) : cam_.pose.pos - P.head.point(F.center));
    const int near_ = to.x > 0 ? 1 : -1;
    const double yaw = std::fabs(det::atan2(to.x, -to.y)) * 180 / kPi, turn = sat((yaw - 52) / 34), slack = 0.012 + 0.016 * turn;
    const auto find = [&](Pt at, Pt& out) {
        double best = 1e9;
        Vec3 p;
        for (const FaceTri& t : tris) {
            const Vec3 &a = t.r[0], &e = t.r[1], &c = t.r[2];
            const double d = (e.x - a.x) * (c.z - a.z) - (e.z - a.z) * (c.x - a.x);
            if (std::fabs(d) < 1e-14) continue;
            const double u = ((at.x - a.x) * (c.z - a.z) - (at.y - a.z) * (c.x - a.x)) / d, v = ((e.x - a.x) * (at.y - a.z) - (e.z - a.z) * (at.x - a.x)) / d;
            if (u < -1e-6 || v < -1e-6 || u + v > 1 + 1e-6) continue;
            const double y = a.y + (e.y - a.y) * u + (c.y - a.y) * v;
            if (y < best) { best = y; p = t.p[0] * (1 - u - v) + t.p[1] * u + t.p[2] * v; }
        }
        if (best > 1e8) return false;
        out = onScreen(p);
        const int x = int(out.x), y = int(out.y);
        return x >= 0 && y >= 0 && x < W_ && y < H_ && awayOf(p) < awayAt(b, px(x, y)) + slack;
    };
    // Curva sobre la cara, en altos de cabeza. Se corta donde la cara la tapa.
    const auto curve = [&](const Path2& q, Path2& out, double need = 0.6) {
        const Path2 fine = curveThrough(q, 6);
        Path2 run;                                                  // queda el tramo visible más largo
        out.clear();
        for (const Pt& k : fine) {
            Pt at;
            const bool ok = find(k, at);
            if (ok && (run.empty() || length(at - run.back()) < 0.03 * P.headPx)) run.push_back(at);       // un salto es otra parte de la cara
            else { if (run.size() > out.size()) out = run; run.clear(); if (ok) run.push_back(at); }
        }
        if (run.size() > out.size()) out = run;
        return double(out.size()) >= need * double(fine.size()) && out.size() > 2;
    };
    const auto closed = [](Path2 a, const Path2& c) { a.insert(a.end(), c.rbegin(), c.rend()); return std::vector<Path2>{std::move(a)}; };
    const auto tint = [&](Color c) { return aired(c, P.away); };
    const double fem = body.get("sexo"), H = P.headPx, line = std::max(H * 0.0105, 0.45 * ss_);
    const Color ink = tint(st_.ink), paper = st_.paper, flesh = body.color("piel");
    const Color shadow = tint(dusk(flesh, true)), hair = pen() ? st_.ink : mixed(body.color("pelo"), st_.ink, 0.45), iris = pen() ? mixed(paper, st_.ink, 0.6) : body.color("ojos");
    const int eyes = int(body.get("ojos_forma") + 0.5);
    const EyeShape E = eyeShape(eyes);
    const double lash = body.get("pestanas"), girl = std::clamp(fem * std::min(lash, 1.0) + std::max(lash - 1, 0.0), 0.0, 1.3);
    const double wide = F.eyeW * (1.10 + 0.16 * fem), ez = F.eyeZ - 0.004;
    const double age = std::max(body.get("arrugas"), sat((body.get("edad") - 48) / 34)), kid = sat((15 - body.get("edad")) / 7);
    const Color soft = pen() ? ink : tint(scaled(flesh, 0.52, 0.40, 0.38));             // líneas de la piel: arrugas, pliegues
    const auto mark = [&](const Path2& q, double w, Color c, double in = 0.4, double out = 0.5, double need = 0.6) { Path2 l; if (curve(q, l, need)) cv.stroke(l, taper(l.size(), w, in, out), c, 1, skinOnly); };
    // Figura plana sobre la cara, punto a punto.
    const auto shape2 = [&](const Path2& q, Path2& out) { out.clear(); for (const Pt& k : q) { Pt p; if (find(k, p)) out.push_back(p); } return out.size() * 10 > q.size() * 7 && out.size() > 2; };
    for (const int side : {1, -1}) {
        const int state = int(body.get(side > 0 ? "ojo_izq" : "ojo_der") + 0.5), sign = state == 0 ? int(face.mark + 0.5) : 0;   // 1 cerrado, 2 falta, 3 ciego
        const double push = side == near_ ? 0.058 * turn : 0;
        const double open = state == 1 || state == 2 ? 0 : (side > 0 ? face.eyeL : face.eyeR) * (1 - 0.55 * body.get("parpado"));
        const auto at = [&](double e, double v) { return Pt{side * (F.eyeX * 1.02 + push + e * wide * (sign && side == near_ ? 1 - 0.50 * turn : 1)), ez + v * wide}; };
        const double hi = (E.up * 0.81 + 0.20 * fem) * open, lo = (E.lo * 0.88 + 0.04 * fem) * std::min(open, 1.15), k = E.round;
        const auto bulge = [&](double t) { const double r = std::max(0.0, 1 - t * t); return (1 - k) * pow34(r) + k * std::sqrt(r); };
        // El punto más alto cae hacia la nariz y el más bajo hacia la sien: así el ojo mira, no es una almendra simétrica.
        const auto up = [&](double e) { return E.tilt * e + hi * bulge((e + 0.08) / (e < -0.08 ? 0.92 : 1.08)); };
        const auto down = [&](double e) { return E.tilt * e - lo * (1 - face.smile * 0.6) * bulge((e - 0.10) / (e > 0.10 ? 0.90 : 1.10)); };
        Path2 U, D, top, low;
        for (int i = 0; i <= 8; ++i) { const double e = -1 + i / 4.0; U.push_back(at(e, up(e))); D.push_back(at(e, down(e))); }
        if (sign) {                                                // ojos de historieta
            Path2 q, l;
            const auto ring = [&](double r) { Path2 c; for (int i = 0; i < 32; ++i) { const auto [sn, cs] = det::sincos(2 * kPi * i / 32); c.push_back(at(r * cs, r * sn)); } return c; };
            if (sign == 1) {                                       // espiral
                if (shape2(ring(1.02), l)) { cv.fill({l}, tint(pen() ? paper : Color{250, 247, 242}), 1, skinOnly); l.push_back(l[0]); cv.stroke(l, std::vector<double>(l.size(), line), ink, 1, skinOnly); }
                for (int i = 0; i <= 60; ++i) { const double t = i / 60.0; const auto [sn, cs] = det::sincos(side * t * 5.4 * kPi); q.push_back(at(0.86 * t * cs, 0.86 * t * sn)); }
                if (shape2(q, l)) cv.stroke(l, taper(l.size(), line * 1.6, 0.1, 0.2), ink, 1, skinOnly);
            } else if (sign == 2 || sign == 3) {                   // corazón, estrella
                const auto put = [&](double size) {
                    Path2 c;
                    for (int i = 0; i < 40; ++i) {
                        const double a = 2 * kPi * i / 40;
                        const auto [sn, cs] = det::sincos(a);
                        if (sign == 2) c.push_back(at(size * sn * sn * sn, size * (0.81 * cs - 0.31 * det::cos(2 * a) - 0.125 * det::cos(3 * a) - 0.06 * det::cos(4 * a)) + 0.08));
                    }
                    if (sign == 3) for (int i = 0; i < 10; ++i) { const auto [sn, cs] = det::sincos(kPi * i / 5); const double r = size * (i & 1 ? 0.48 : 1.12); c.push_back(at(r * sn, r * cs)); }
                    return c;
                };
                if (shape2(put(1.10), l)) {
                    cv.fill({l}, tint(pen() ? mixed(paper, st_.ink, 0.35) : sign == 2 ? Color{226, 44, 78} : Color{255, 206, 60}), 1, skinOnly);
                    l.push_back(l[0]);
                    cv.stroke(l, std::vector<double>(l.size(), line * 1.5), ink, 1, skinOnly);
                }
                if (sign == 2) mark({at(-0.62, 0.20), at(-0.55, 0.46), at(-0.30, 0.52)}, line * 2.2, {255, 255, 255});
            } else if (sign == 4) {                                // apretados: > <
                mark({at(0.85, 0.72), at(0.10, 0.34), at(-0.75, 0.0)}, line * 3.0, ink, 0.5, 0.15);
                mark({at(0.85, -0.72), at(0.10, -0.34), at(-0.75, 0.0)}, line * 3.0, ink, 0.5, 0.15);
            } else if (shape2(ring(0.32), l)) cv.fill({l}, ink, 1, skinOnly);
        } else if (open > 0.12) {
            if (!curve(U, top, 0.40) || !curve(D, low, 0.40)) continue;
            Path2 K, fold;
            const double gap = eyes == 3 ? 0.18 : 0.30;            // los rasgados casi no enseñan párpado
            for (int i = 0; i <= 8; ++i) { const double e = -1.02 + i / 3.9; K.push_back(at(e, up(e) + gap - 0.10 * std::fabs(e))); }
            const bool crease = curve(K, fold);
            if (crease) cv.fill(closed(fold, top), shadow, 0.55, skinOnly);
            const std::vector<Path2> eye = closed(top, low);
            const Path2& ring = eye[0];
            const auto inEye = [&](int x, int y) {
                bool in = false;
                for (size_t i = 0, j = ring.size() - 1; i < ring.size(); j = i++)
                    if ((ring[i].y > y + 0.5) != (ring[j].y > y + 0.5) && x + 0.5 < (ring[j].x - ring[i].x) * (y + 0.5 - ring[i].y) / (ring[j].y - ring[i].y) + ring[i].x) in = !in;
                return in && mine(x, y);
            };
            cv.fill(eye, tint(pen() ? paper : Color{250, 247, 242}), 1, skinOnly);
            Path2 V, under;
            for (int i = 0; i <= 8; ++i) { const double e = -1 + i / 4.0; V.push_back(at(e, up(e) - 0.20 * open)); }
            if (curve(V, under)) cv.fill(closed(top, under), tint(pen() ? mixed(paper, st_.ink, 0.2) : Color{196, 190, 204}), 1, inEye);
            const auto disc = [&](double gx, double gy, double rx, double ry) {
                Path2 q;
                for (int i = 0; i < 32; ++i) { const auto [sn, cs] = det::sincos(2 * kPi * i / 32); Pt p; const Pt want = at(gx + rx * cs, gy + ry * sn); if (find(want, p) || p.x != 0) q.push_back(p); }
                return std::vector<Path2>{q};
            };
            const bool blind = state == 3;
            const Color own = blind ? Color{206, 212, 214} : iris;
            const double r = (E.iris / 0.44) * (0.46 + 0.06 * fem + 0.05 * kid), tall = E.tall, gx = side * face.gazeX * 0.30 + 0.02 - 0.30 * (side == near_ ? turn : 0), gy = 0.12 * std::min(1.0, open) + face.gazeY * 0.20;
            cv.fill(disc(gx, gy, r, r * 1.04 * tall), tint(scaled(own, 0.38, 0.38, 0.42)), 1, inEye);
            cv.fill(disc(gx, gy - 0.05, r * 0.80, r * 0.82 * tall), tint(own), 1, inEye);
            cv.fill(disc(gx, gy - 0.22 * tall, r * 0.55, r * 0.40 * tall), tint(mixed(own, {255, 255, 255}, 0.35)), 1, inEye);
            if (!blind) cv.fill(disc(gx, gy + 0.02, r * 0.42 * face.pupil, r * 0.46 * face.pupil * tall), tint({20, 16, 20}), 1, inEye);
            cv.fill(disc(gx + side * (light2_.x > 0 ? 0.20 : -0.20), gy + 0.20 * tall, r * 0.26, r * 0.26), {255, 255, 255}, 1, inEye);
            if (kid > 0.3 || tall > 1.2) cv.fill(disc(gx - side * (light2_.x > 0 ? 0.20 : -0.20), gy - 0.26 * tall, r * 0.13, r * 0.13), {255, 255, 255}, 1, inEye);
            // Párpado de arriba, más grueso hacia fuera; en un hombre, más corto y seco.
            std::vector<double> w(top.size());
            for (size_t i = 0; i < w.size(); ++i) { const double t = double(i) / double(w.size() - 1); w[i] = line * (1 + (1.5 + 1.4 * girl) * pow34(t)) * std::min(1.0, t / 0.12 + 0.25); }
            Path2 lid = top, tail;
            if (girl > 0.4 && kid < 0.8 && curve({at(1, up(1)), at(1.10 + 0.10 * girl, up(1) + 0.02 + 0.10 * girl)}, tail, 0.9))
                for (size_t i = 1; i < tail.size(); ++i) { lid.push_back(tail[i]); w.push_back(w[top.size() - 1] * (1 - double(i) / double(tail.size() - 1))); }
            else w.back() *= 0.4;
            cv.stroke(lid, w, ink, 1, skinOnly);
            if (girl > 0.4) for (int i = 0; i < 3; ++i) {
                const double e = 0.45 + 0.24 * i, l = 0.75 + 0.35 * girl;
                Path2 q;
                if (curve({at(e, up(e)), at(e + 0.10 * l, up(e) + 0.12 * l), at(e + 0.24 * l, up(e) + (0.20 + 0.02 * i) * l)}, q, 0.9)) cv.stroke(q, taper(q.size(), line * 1.5, 0, 1), ink, 1, skinOnly);
            }
            const Path2 l2(low.begin() + long(low.size() * (E.round > 0.4 ? 20 : 45) / 100), low.end());
            cv.stroke(l2, taper(l2.size(), line, 0.7, 0.1), ink, 1, skinOnly);
            if (crease && fold.size() > 6) { const Path2 q(fold.begin() + long(fold.size() / 7), fold.end() - long(fold.size() / 9)); cv.stroke(q, taper(q.size(), line * 0.8, 0.4, 0.4), ink, 0.85, skinOnly); }
            if (face.smile > 0.35) mark({at(-0.55, -lo - 0.26), at(0.15, -lo - 0.36), at(0.80, -lo - 0.18)}, line * 0.9, soft);    // la mejilla empuja al sonreír
        } else {                                                   // cerrado: una curva hacia abajo, o hacia arriba si ríe
            const double bow = 0.34 - 0.86 * face.smile;
            const auto z = [&](double e) { return E.tilt * e - (0.02 + 0.10 * (1 - face.smile)) - bow * std::max(0.0, 1 - e * e); };
            Path2 K, lid;
            for (int i = 0; i <= 8; ++i) { const double e = -1 + i / 4.0; K.push_back(at(e, z(e))); }
            if (!curve(K, lid, 0.40)) continue;
            std::vector<double> w(lid.size());
            for (size_t i = 0; i < w.size(); ++i) { const double t = double(i) / double(w.size() - 1); w[i] = line * (1.1 + (0.9 + 0.7 * girl) * pow34(t)) * std::min(1.0, std::min(t / 0.18, (1 - t) / 0.10) + 0.25); }
            cv.stroke(lid, w, ink, 1, skinOnly);
            if (bow > 0) mark({at(-0.75, 0.16), at(0.05, 0.26), at(0.85, 0.16)}, line * 0.8, soft);      // pliegue del párpado
            if (girl > 0.4) for (int i = 0; i < 3; ++i) {
                const double e = 0.38 + 0.27 * i, d = bow > 0 ? -1 : 0.7;
                Path2 q;
                if (curve({at(e, z(e)), at(e + 0.10, z(e) + 0.13 * d), at(e + 0.25, z(e) + 0.19 * d)}, q, 0.9)) cv.stroke(q, taper(q.size(), line * 1.4, 0, 1), ink, 1, skinOnly);
            }
        }
        // Ceja: la misma forma que elige el usuario, como una pincelada con pelos sueltos en el arranque.
        const int shape = int(body.get("cejas_forma") + 0.5);
        const double lift = 0.026 * (face.browLift + (side < 0 ? face.browLiftR : 0)) + E.lift + 0.012 * fem;
        const auto browAt = [&](double e, double v) {
            const double form = shape == 1 ? 0.017 * e * e - 0.004 : shape == 2 ? 0.010 - 0.022 * e * e : shape == 3 ? (e < 0.25 ? 0.030 * (e + 0.35) : 0.018 - 0.045 * (e - 0.25)) : shape == 4 ? -0.020 * e : 0;
            return Pt{side * (F.eyeX + push + e * F.eyeW * 1.54), F.browZ + 0.022 + lift + form + 0.032 * face.browTilt * e - 0.028 * (e - 0.25) * (e - 0.25) + v};
        };
        Path2 q, brow;
        for (int i = 0; i <= 6; ++i) q.push_back(browAt(-0.92 + i * 0.30, 0));
        const double thick = std::min(body.get("cejas"), 2.5);
        if (thick > 0.05 && curve(q, brow, 0.45)) {
            std::vector<double> w(brow.size());
            const double most = H * (0.034 - 0.014 * fem) * std::sqrt(thick) * (1 - 0.25 * kid);
            for (size_t i = 0; i < w.size(); ++i) { const double t = double(i) / double(w.size() - 1); w[i] = std::max(most * std::min(1.0, 0.45 + t * 2.6) * std::sqrt(1 - t), 0.4 * ss_); }
            const Color c = tint(age > 0.6 && !pen() ? mixed(hair, {200, 200, 204}, 0.5 * age) : hair);
            cv.stroke(brow, w, c, 1, skinOnly);
            if (thick > 1.3 || (fem < 0.4 && kid < 0.3)) for (int i = 0; i < 4; ++i) {
                const double e = -0.92 + 0.24 * i, v = 0.010 * std::sqrt(thick);
                mark({browAt(e - 0.04, -v * 0.4), browAt(e + 0.04, v * 1.25), browAt(e + 0.14, v * 1.7)}, line * 1.3, c, 0, 1, 0.8);
            }
        }
        if (face.browTilt > 0.55) mark({{side * 0.030, F.browZ + 0.055}, {side * 0.022, F.browZ + 0.024}, {side * 0.030, F.browZ - 0.004}}, line * 1.2, ink);      // ceño
        // La edad: ojeras, patas de gallo y el pliegue de la nariz a la boca.
        const double bags = std::max(body.get("ojeras"), age * 0.6);
        if (bags > 0.10) mark({at(-0.80, -lo - 0.30), at(-0.05, -lo - 0.52), at(0.70, -lo - 0.36)}, line * (0.7 + 0.7 * bags), soft);
        if (age > 0.12) for (int i = -1; i <= 1; ++i) mark({at(1.32, 0.10 * i), at(1.55, 0.24 * i + 0.02), at(1.70 + 0.25 * age, 0.42 * i)}, line * (0.6 + 0.6 * age), soft, 0.2, 0.7);
        const double cheek = std::max(age, 0.8 * sat((face.mouthCurve - 0.45) / 0.5) * sat(face.mouthOpen * 2) * (1 - kid));
        if (cheek > 0.12) {
            const double x0 = F.noseW * 1.45, x1 = std::max(F.mouthW * face.mouthWidth * 1.14, x0 + 0.035);
            const double e = std::min(1.0, 0.55 + 0.5 * cheek), z0 = F.noseZ + 0.014, z1 = F.mouthZ + 0.012 - 0.03 * age;
            mark({{side * x0, z0}, {side * (x0 + (x1 - x0) * 0.62 * e), z0 + (z1 - z0) * 0.45 * e}, {side * (x0 + (x1 - x0) * e), z0 + (z1 - z0) * e}}, line * (0.9 + 0.8 * cheek), soft, 0.25, 0.6);
        }
        if (age > 0.5) mark({{side * 0.205, -0.150}, {side * 0.190, -0.205}, {side * 0.150, -0.250}}, line * age, soft);     // mejilla hundida
    }
    if (age > 0.10) for (int i = 0; i < 3; ++i) {                  // frente, en trazos partidos
        if (age < 0.15 + 0.2 * i) break;
        const double z = 0.135 + 0.040 * i, x = 0.155 - 0.025 * i, cut = 0.04 * (i & 1 ? 1 : -1);
        mark({{-x, z - 0.006}, {-x * 0.5 + cut * 0.5, z + 0.006}, {cut - 0.012, z}}, line * (0.7 + 0.7 * age), soft);
        mark({{cut + 0.012, z - 0.002}, {x * 0.5 + cut * 0.5, z + 0.006}, {x, z - 0.008}}, line * (0.7 + 0.7 * age), soft);
    }
    {   // Nariz: cada forma con su trazo. De frente, un lado del caballete; girada, el perfil ya lo da el contorno.
        const int kind = int(body.get("nariz_forma") + 0.5);
        const double nz = F.noseZ, nw = F.noseW * (kind == 3 ? 1.25 : kind == 4 ? 1.30 : kind == 5 ? 0.78 : kind == 1 ? 0.92 : 1), lift = kind == 1 ? 0.010 : kind == 2 ? -0.008 : 0;
        const double wing = yaw < 24 ? 1.02 : 1.10;
        const int s2 = near_, dark = light2_.x > 0 ? -1 : 1;       // lado en sombra, en la imagen
        const int d2 = (onScreen(P.head.point(F.center + Vec3{0.1 * F.unit, 0, 0})).x > onScreen(P.head.point(F.center)).x ? 1 : -1) * dark;
        Path2 q, t, n;
        if (yaw < 80 && curve({{-nw * 0.80, nz - 0.004}, {0, nz - 0.026}, {nw * 0.80, nz - 0.004}}, q, 0.4) && curve({{-nw * 0.5, nz + 0.006 + lift}, {0, nz + 0.004 + lift}, {nw * 0.5, nz + 0.006 + lift}}, t, 0.4)) cv.fill(closed(q, t), shadow, 0.9, skinOnly);
        if (kid < 0.5 && yaw < 24) {
            const double x = F.noseW * (kind == 4 ? 0.62 : kind == 5 ? 0.36 : 0.50), z0 = F.eyeZ - 0.022, z1 = nz + 0.060;
            if (kind == 2) mark({{d2 * x * 0.8, z0 + 0.012}, {d2 * x * 1.45, z0 - 0.040}, {d2 * x * 0.95, z1}}, line * 1.3, ink, 0.4, 0.5);        // caballete
            else if (kind != 3) mark({{d2 * x * 0.85, fem > 0.5 ? (z0 + z1) / 2 : z0}, {d2 * x * 0.80, (z0 + z1) / 2 - 0.01}, {d2 * x * 1.05, z1}}, line * (0.95 - 0.25 * fem), ink, 0.5, 0.5);
        }
        if (kind == 3) mark({{-nw * 0.62, nz + 0.030}, {-nw * 0.40, nz - 0.012}, {0, nz - 0.022}, {nw * 0.40, nz - 0.012}, {nw * 0.62, nz + 0.030}}, line * 1.3, ink, 0.4, 0.4, 0.5);
        else if (kid < 0.5 && yaw < 60) mark({{-nw * 0.26, nz - 0.013 + lift}, {0, nz - 0.021 + lift * 0.6}, {nw * 0.26, nz - 0.013 + lift}}, line * 1.2, ink, 0.4, 0.4, 0.5);
        if (kid > 0.5) { mark({{-nw * 0.55, nz - 0.004}, {0, nz - 0.020}, {nw * 0.55, nz - 0.004}}, line * 1.5, ink, 0.45, 0.45, 0.4); }
        else for (const int k : {s2, -s2}) {
            const bool main = k == s2;
            if (curve({{k * nw * 0.24, nz - 0.012 + lift}, {k * nw * 0.48, nz + 0.002 + lift}, {k * nw * 0.72, nz - 0.006}}, n, main ? 0.5 : 0.8)) cv.stroke(n, taper(n.size(), line * (main ? 2.2 : 1.7) * (kind == 1 ? 1.25 : 1), 0.35, 0.6), ink, 1, skinOnly);
            if (curve({{k * nw * 0.84, nz + 0.040}, {k * nw * wing, nz + 0.018}, {k * nw * 0.84, nz - 0.008}}, n, main ? 0.5 : 0.7)) cv.stroke(n, taper(n.size(), line * (main ? 1.3 : 1.0) * (1 - 0.2 * fem), 0.6, 0.4), ink, 0.9, skinOnly);
        }
    }
    {   // Boca
        const double w = F.mouthW * face.mouthWidth * (1.02 - 0.12 * face.mouthOpen);
        const auto mid = [&](double e) {
            return F.mouthZ + 0.034 * face.mouthCurve * (e * e - 0.40) + 0.024 * face.mouthSkew * e * (0.4 + 0.6 * e * (face.mouthSkew > 0 ? 1 : -1)) + 0.011 * face.mouthWave * det::sin(e * 7.5) - (std::fabs(e) < 0.25 ? 0.003 * det::cos(e * 2 * kPi) : 0);
        };
        const double gape = 0.022 * face.mouthOpen, drop = 0.040 * face.mouthOpen + 0.020 * face.teeth, fat = 0.024 * body.get("labios") * (0.8 + 0.3 * fem) * (1 - 0.3 * kid);
        const bool wideOpen = face.mouthOpen + face.teeth > 0.06;
        const auto row = [&](const std::function<double(double)>& z) { Path2 q; for (int i = 0; i <= 8; ++i) { const double e = -1 + i / 4.0; q.push_back({e * w, z(e)}); } return q; };
        const auto arch = [](double e) { return std::sqrt(std::max(0.0, 1 - e * e)); };
        const auto high = [&](double e) { return mid(e) + gape * arch(e) * arch(e); };
        const auto under = [&](double e) { return mid(e) - drop * arch(e); };
        const double need = 0.45 - 0.20 * sat((yaw - 15) / 40);
        Path2 a, c, lipUp, lipLow;
        const double full = std::max(fem, 0.75 * sat((body.get("labios") - 1.2) / 0.5));
        const Color lip = tint(pen() ? mixed(paper, st_.ink, 0.22) : full > 0.4 ? body.color("labios") : mixed(flesh, body.color("labios"), 0.35));
        if (curve(row(high), a, need) && (!wideOpen || curve(row(under), c, need))) {
            if (!wideOpen) c = a;
            const bool painted = full > 0.4 || wideOpen;
            if (painted && curve(row([&](double e) { return high(e) + fat * 0.80 * arch(e) * (1 - 0.28 * std::max(0.0, 1 - 40 * e * e)); }), lipUp, need)) cv.fill(closed(lipUp, a), pen() ? lip : scaled(lip, 0.80, 0.74, 0.78), 1, skinOnly);
            if (painted && curve(row([&](double e) { return (wideOpen ? under(e) : high(e)) - fat * 1.25 * arch(e); }), lipLow, need)) {
                cv.fill(closed(lipLow, c), lip, 1, skinOnly);
                if (!pen() && full > 0.4 && !wideOpen) mark({{near_ * w * 0.02 - w * 0.18, high(0) - fat * 0.62}, {near_ * w * 0.02, high(0) - fat * 0.70}, {near_ * w * 0.02 + w * 0.18, high(0) - fat * 0.62}}, line * 1.4, mixed(lip, {255, 255, 255}, 0.45));
            }
            if (wideOpen) {
                const std::vector<Path2> hole = closed(a, c);
                cv.fill(hole, tint(pen() ? mixed(st_.ink, paper, 0.15) : Color{74, 22, 26}), 1, skinOnly);
                const bool clench = face.teeth > 0.3 && face.mouthOpen < 0.25;
                Path2 t;
                if (curve(row([&](double e) { return high(e) - (high(e) - under(e)) * (clench ? 1.0 : 0.34); }), t, need)) cv.fill(closed(a, t), tint(pen() ? paper : Color{248, 245, 238}), 1, skinOnly);
                Path2 t1, t2;
                if (!clench && face.mouthOpen > 0.3 && !pen() && curve(row([&](double e) { return under(e) + (high(e) - under(e)) * 0.34 * arch(e * 1.3); }), t1, need)) cv.fill(closed(t1, c), tint({196, 92, 96}), 1, skinOnly);
                if (clench && curve(row([&](double e) { return (high(e) + under(e)) / 2; }), t2, need)) cv.stroke(t2, taper(t2.size(), line * 0.8, 0.2, 0.2), ink, 0.8, skinOnly);
                if (clench) for (int i = -2; i <= 2; ++i) { const double e = i * 0.30; mark({{e * w, high(e)}, {e * w, (high(e) + under(e)) / 2}, {e * w, under(e)}}, line * 0.55, ink, 0.2, 0.2); }
                cv.stroke(c, taper(c.size(), line * 1.4, 0.25, 0.25), ink, 1, skinOnly);
            }
            std::vector<double> ww(a.size());
            for (size_t i = 0; i < ww.size(); ++i) {
                const double t = double(i) / double(ww.size() - 1), e = std::fabs(2 * t - 1), corner = std::max(0.0, 1 - 16 * (e - 0.8) * (e - 0.8)), center = std::max(0.0, 1 - 10 * e * e);
                ww[i] = line * (0.95 + 0.45 * corner + 0.4 * center) * std::min(1.0, std::min(t, 1 - t) / 0.12 + 0.12) * (wideOpen ? 1.25 : 1);
            }
            cv.stroke(a, ww, ink, 1, skinOnly);
            if (face.fangs > 0.5) for (const int k : {1, -1}) {                       // colmillos: asoman aunque la boca esté cerrada
                const double e0 = k * 0.42, e1 = k * 0.66, e = k * 0.54, down = wideOpen ? 0.036 : 0.030;
                Path2 f;
                if (!shape2({{e0 * w, high(e0)}, {(e0 + e) / 2 * w, high(e) - down * 0.55}, {e * w, high(e) - down}, {(e + e1) / 2 * w, high(e) - down * 0.55}, {e1 * w, high(e1)}}, f)) continue;
                cv.fill({f}, tint(pen() ? paper : Color{250, 247, 240}), 1, skinOnly);
                cv.stroke(f, taper(f.size(), line * 1.1, 0, 0), ink, 1, skinOnly);
            }
            if (face.tongue > 0.05) {                                                 // lengua fuera
                const double x = 0.018 * (face.mouthSkew >= 0 ? 1 : -1), r = 0.040 + 0.006 * face.tongue, z0 = mid(x / w) - 0.003, z1 = under(x / w) - 0.020 - 0.075 * face.tongue;
                Path2 q, l;
                q.push_back({x - r * 0.92, z0});
                for (int i = 0; i <= 10; ++i) { const auto [sn, cs] = det::sincos(kPi * i / 10); q.push_back({x - r * cs, z1 + (z0 - z1) * 0.42 * (1 - sn)}); }
                q.push_back({x + r * 0.92, z0});
                if (shape2(q, l)) {
                    cv.fill({l}, tint(pen() ? mixed(paper, st_.ink, 0.12) : Color{224, 108, 116}), 1, skinOnly);
                    l = curveThrough(l, 4);
                    cv.stroke(l, taper(l.size(), line * 1.3, 0.05, 0.05), ink, 1, skinOnly);
                    mark({{x, z0 - 0.006}, {x + 0.002, (z0 + z1) / 2}, {x, z1 + (z0 - z1) * 0.35}}, line, pen() ? ink : tint({160, 56, 70}));
                }
            }
            // Comisuras: un hoyuelo al sonreír, una sombra hacia abajo con la pena.
            if (std::fabs(face.mouthCurve) > 0.35) for (const int k : {1, -1}) {
                const double z = mid(1), d = face.mouthCurve > 0 ? 1 : -1;
                mark({{k * w * 1.05, z + 0.016 * d}, {k * w * (1.10 + 0.03 * d), z + 0.002 * d}, {k * w * 1.04, z - 0.012 * d}}, line * 1.1, ink, 0.5, 0.5, 0.8);
            }
            Path2 sh;
            const double z = F.mouthZ - 0.054 * (0.75 + 0.25 * body.get("labios")) - (wideOpen ? drop : 0);
            if (face.tongue < 0.05 && curve({{-w * 0.42, z + 0.004}, {0, z - 0.004}, {w * 0.42, z + 0.004}}, sh, 0.7)) cv.stroke(sh, taper(sh.size(), line * (fem > 0.4 ? 1.0 : 1.6), 0.5, 0.5), fem > 0.4 || kid > 0.3 ? soft : ink, 0.8, skinOnly);
        }
    }
    {   // Oreja del lado visible: el borde de dentro y el hueco.
        const double er = body.get("orejas");
        std::vector<FaceTri> ear;
        for (size_t t = s.layers[0].firstTri; t < s.layers[0].firstTri + s.layers[0].tris; ++t) {
            if (s.bones[s.owner[t]].name != "cabeza") continue;
            FaceTri q;
            bool in = true;
            for (size_t k = 0; k < 3; ++k) { const uint32_t v = s.idx[t * 3 + k]; q.r[k] = (s.pos[v] - F.center) * (1 / F.unit); q.p[k] = P.skin->pos[v]; in &= q.r[k].x * near_ > 0.24 && std::fabs(q.r[k].y - 0.05) < 0.12 * er && std::fabs(q.r[k].z + 0.05) < 0.16 * er; }
            if (in) ear.push_back(q);
        }
        const auto on = [&](Pt g, Pt& out) {                       // g: (y, z), se proyecta desde el lado
            double best = -1e9;
            Vec3 p;
            for (const FaceTri& t : ear) {
                const Vec3 &a = t.r[0], &e = t.r[1], &c = t.r[2];
                const double d = (e.y - a.y) * (c.z - a.z) - (e.z - a.z) * (c.y - a.y);
                if (std::fabs(d) < 1e-14) continue;
                const double u = ((g.x - a.y) * (c.z - a.z) - (g.y - a.z) * (c.y - a.y)) / d, v = ((e.y - a.y) * (g.y - a.z) - (e.z - a.z) * (g.x - a.y)) / d;
                if (u < -1e-6 || v < -1e-6 || u + v > 1 + 1e-6) continue;
                const double x = near_ * (a.x + (e.x - a.x) * u + (c.x - a.x) * v);
                if (x > best) { best = x; p = t.p[0] * (1 - u - v) + t.p[1] * u + t.p[2] * v; }
            }
            if (best < -1e8) return false;
            out = onScreen(p);
            const int x = int(out.x), y = int(out.y);
            return x >= 0 && y >= 0 && x < W_ && y < H_ && mine(x, y) && awayOf(p) < awayAt(b, px(x, y)) + 0.006;
        };
        const auto line2 = [&](const Path2& q, double w) {
            Path2 l;
            for (Pt k : curveThrough(q, 6)) { Pt p; if (on({0.052 + k.x * er, -0.050 + k.y * er}, p)) l.push_back(p); }
            if (l.size() > 5) cv.stroke(l, taper(l.size(), w, 0.35, 0.5), ink, 0.95, skinOnly);
        };
        line2({{-0.034, 0.040}, {-0.014, 0.074}, {0.018, 0.072}, {0.036, 0.036}, {0.030, -0.014}, {0.010, -0.046}}, line * 1.0);
        line2({{0.012, 0.036}, {0.016, 0.006}, {0.000, -0.024}, {-0.022, -0.030}}, line * 1.4);
    }
}
// ---- Pelo: cada peinado se dibuja a su manera, con curvas que nacen en su malla y siguen su caída.
//   Lock: mechón con relleno; Hair: solo una línea (pelo recogido, barba, rapado); Curl: un rizo.
enum class Stroke : uint8_t { Lock, Hair, Curl };
struct Lock {
    Stroke kind = Stroke::Lock;
    std::vector<Vec3> p, side;
    std::vector<double> width;
    Path2 l, r, mid;
    std::vector<double> away;
    std::vector<char> seen;                    // por tramos: si lo tapa la propia cabeza
    double order = 0, radius = 0;
    int seed = 0;
    bool longer = false, thin = false, beard = false;
};
enum class Fall { Front, Part, Middle, Back, Twin, Up, Spikes, Crest, Messy, Curls, Beard, Shaved, Mesh };
// "flow" lo dice en el archivo del peinado. Si falta, una barba se nota por el sitio y el resto, por el largo.
static Fall fallOf(const Json& wear, const Skin& s, const Skin::Layer& layer) {
    static const std::map<std::string, Fall> names = {{"frente", Fall::Front}, {"raya", Fall::Part}, {"medio", Fall::Middle}, {"atras", Fall::Back}, {"dos", Fall::Twin}, {"arriba", Fall::Up}, {"puntas", Fall::Spikes},
        {"cresta", Fall::Crest}, {"revuelto", Fall::Messy}, {"rizo", Fall::Curls}, {"barba", Fall::Beard}, {"rape", Fall::Shaved}, {"malla", Fall::Mesh}};
    const auto it = names.find(wear.string("flow", ""));
    if (it != names.end()) return it->second;
    if (wear.string("pattern", "") == "rizo") return Fall::Curls;
    double y = 0, z = 0, low = 1e9;
    for (size_t t = layer.firstTri * 3; t < (layer.firstTri + layer.tris) * 3; ++t) { const Vec3& p = s.pos[s.idx[t]]; y += p.y; z += p.z; low = std::min(low, p.z); }
    const double n = std::max<double>(1, double(layer.tris) * 3);
    if (y / n < s.face.center.y - 0.05 * s.face.unit && z / n < s.face.center.z - 0.12 * s.face.unit) return Fall::Beard;
    return low < s.face.center.z - 0.55 * s.face.unit ? Fall::Part : Fall::Front;
}
// Si las líneas interiores de la malla se conservan: trenzas, rastas y peinados sin trazos propios.
static bool meshLines(const Json& wear, const Skin& s, const Skin::Layer& layer) { return fallOf(wear, s, layer) == Fall::Mesh || wear.string("tail", "") == "trenza"; }
// Distancia al cráneo, en altos de cabeza: < 0 dentro. Y el punto de la piel que le toca.
static double overSkull(const Vec3& p, Vec3& root, double wide) {
    const auto ball = [&](Vec3 c, Vec3 r, Vec3& on) {
        const Vec3 d{(p.x - c.x) / r.x, (p.y - c.y) / r.y, (p.z - c.z) / r.z};
        const double l = std::max(length(d), 1e-6);
        on = c + Vec3{d.x * r.x, d.y * r.y, d.z * r.z} * (1 / l);
        return (l - 1) * std::min({r.x, r.y, r.z});
    };
    Vec3 a, b;
    const double u = ball({0, 0.075, 0.16}, {0.345 * wide, 0.420, 0.375}, a), v = ball({0, 0.17, -0.06}, {0.320 * wide, 0.285, 0.300}, b);
    root = u < v ? a : b;
    return std::min(u, v);
}
void growHair(const Person& P, std::vector<Lock>& out) const {
    const Skin& s = *P.skin->skin;
    const double headH = s.face.unit, wide = headWide(*P.body);
    const int detail = P.headPx < 60 * ss_ ? 0 : 1;             // en una cabeza pequeña, menos trazos y más grandes
    for (const Skin::Layer& layer : s.layers) {
        if (layer.wear < 0 || layer.part >= 0 || !layer.tris) continue;
        const Json& wear = P.body->wear[size_t(layer.wear)];
        const Look look = wearLook(*P.body, wear);
        if (!isHair(look)) continue;
        const Fall fall = fallOf(wear, s, layer);
        if (fall == Fall::Mesh) continue;
        // Vértices de la capa, en altos de cabeza, y una rejilla para encontrar el más cercano.
        std::vector<uint32_t> verts;
        for (size_t t = layer.firstTri * 3; t < (layer.firstTri + layer.tris) * 3; ++t) verts.push_back(s.idx[t]);
        std::sort(verts.begin(), verts.end());
        verts.erase(std::unique(verts.begin(), verts.end()), verts.end());
        constexpr double cell = 0.06;
        std::unordered_map<uint64_t, std::vector<uint32_t>> grid;
        const auto key = [](int x, int y, int z) { return uint64_t(uint32_t(x + 512) & 1023) << 20 | uint64_t(uint32_t(y + 512) & 1023) << 10 | uint64_t(uint32_t(z + 512) & 1023); };
        const auto cellOf = [&](double v) { return int(std::floor(v / cell)); };
        std::vector<Vec3> q(verts.size());
        double low = 1e9;
        for (uint32_t i = 0; i < verts.size(); ++i) {
            q[i] = (s.pos[verts[i]] - s.face.center) * (1 / headH);
            grid[key(cellOf(q[i].x), cellOf(q[i].y), cellOf(q[i].z))].push_back(i);
            low = std::min(low, q[i].z);
        }
        const auto nearest = [&](const Vec3& p, uint32_t& best) {
            double d = cell * cell * 1.9;
            bool ok = false;
            const int cx = cellOf(p.x), cy = cellOf(p.y), cz = cellOf(p.z);
            for (int x = cx - 1; x <= cx + 1; ++x) for (int y = cy - 1; y <= cy + 1; ++y) for (int z = cz - 1; z <= cz + 1; ++z) {
                const auto it = grid.find(key(x, y, z));
                if (it == grid.end()) continue;
                for (const uint32_t i : it->second) { const Vec3 e = q[i] - p; const double k = dot(e, e); if (k < d) { d = k; best = i; ok = true; } }
            }
            return ok;
        };
        const auto posed = [&](uint32_t v, const Vec3& p) { return P.skin->pos[verts[v]] + P.head.rotate((p - q[v]) * headH); };
        const bool tied = fall == Fall::Back || fall == Fall::Twin, longer = !tied && fall != Fall::Beard && low < -0.55;
        const bool spiky = fall == Fall::Spikes || fall == Fall::Crest || fall == Fall::Messy, hairs = tied || fall == Fall::Beard || fall == Fall::Shaved;
        const std::string tail = wear.string("tail", "");
        const Json& tj_ = wear["tie"];
        const std::vector<Json> tj = !tj_.isNull() ? tj_.items() : std::vector<Json>{};
        const bool knot = tj.size() == 3;
        const Vec3 tie = knot ? Vec3{tj[0].number() * wide, tj[1].number(), tj[2].number()} : Vec3{0, 0.60, -0.30};
        const auto tieFor = [&](const Vec3& p) { return Vec3{fall == Fall::Twin && p.x < 0 ? -tie.x : tie.x, tie.y, tie.z}; };
        const double part = fall == Fall::Part ? 0.10 : 0;
        const auto flow = [&](const Vec3& p, const Vec3& m, bool loose, int seed) {
            if (loose && tail == "mono") return cross(m, normalized(Vec3{0.35 * (rnd(seed, 71) - 0.5), 0.5, 0.8}));      // vueltas del moño
            if (loose) return Vec3{(p.x - tieFor(p).x) * 0.2, 0.05, -1};
            switch (fall) {
                case Fall::Part: case Fall::Middle: return Vec3{(p.x > part ? 1.0 : -1.0) * std::max(0.12, 0.6 + 1.6 * (p.z - 0.2)), p.y * 0.25, -1.1};
                case Fall::Back: case Fall::Twin: return tieFor(p) - p;
                case Fall::Up: return Vec3{0, 0.5, 1};
                case Fall::Beard: return p.z > -0.20 && std::fabs(p.x) < 0.20 ? Vec3{(p.x > 0 ? 1.0 : -1.0) * (0.3 + 3 * std::fabs(p.x)), 0.1, -0.7} : Vec3{-p.x * 0.8, -0.35, -1};
                case Fall::Shaved: return Vec3{p.x * 0.8, p.y - 0.10, -0.6};
                default: return Vec3{(p.x - 0.04) * 1.25, p.y - 0.16, (p.z - 0.45) * 0.9 - 0.12};
            }
        };
        const double dense = pen() ? 0.8 : 1, small_ = detail ? 1 : 1.35;
        const double gap = small_ * (fall == Fall::Curls ? 0.085 : fall == Fall::Beard ? 0.050 * dense : fall == Fall::Shaved ? 0.065 * dense : tied ? 0.075 * dense : fall == Fall::Messy ? 0.165 : spiky ? 0.125 : longer ? 0.150 : 0.145);
        // Recorrido fijo y disperso, para que las raíces no sigan el orden de la malla.
        const size_t n = verts.size();
        size_t hop = std::max<size_t>(1, n * 5 / 13);
        while (std::gcd(hop, n) != 1) ++hop;
        std::vector<uint32_t> order(n);
        for (size_t k = 0, i = 0; k < n; ++k, i = (i + hop) % n) order[k] = uint32_t(i);
        Vec3 root;
        if (spiky) {                                    // las puntas de la malla, primero
            std::vector<int> out_(n);
            for (size_t i = 0; i < n; ++i) out_[i] = int(overSkull(q[i], root, wide) * 40);
            std::stable_sort(order.begin(), order.end(), [&](uint32_t a, uint32_t c) { return out_[a] > out_[c]; });
        }
        std::vector<uint32_t> seeds;
        for (const uint32_t i : order) {
            const Vec3 p = q[i];
            if (longer && (p.z < -0.35 || (p.z < 0.02 && rnd(int(i), 5) > 0.35))) continue;
            if (fall == Fall::Front && p.z < 0.02 && p.y < 0.02) continue;                  // junto a la mejilla solo saldrían astillas
            // Solo la cara exterior: la de dentro mira hacia la cabeza.
            const Vec3 from = fall == Fall::Beard ? Vec3{0, 0.10, -0.15} : Vec3{0, 0.06, 0.08};
            const bool loose = tied && knot && overSkull(p, root, wide) > 0.045;
            if (!loose && dot(s.nrm[verts[i]], p - from) < 0) continue;
            if (loose && tail == "trenza") continue;
            const double g = loose && tail == "suelta" ? 0.10 : gap;
            if (std::any_of(seeds.begin(), seeds.end(), [&](uint32_t o) { const Vec3 e = q[o] - p; return dot(e, e) < g * g; })) continue;
            seeds.push_back(i);
        }
        const auto calm = [](std::vector<Vec3>& line, int times) {
            for (int k = 0; k < times; ++k) {
                const std::vector<Vec3> was = line;
                for (size_t i = 1; i + 1 < line.size(); ++i) line[i] = (was[i - 1] + was[i] * 2 + was[i + 1]) * 0.25;
            }
        };
        for (size_t k = 0; k < seeds.size(); ++k) {
            const int seed = int(k) + 1000 * layer.wear;
            Lock o;
            o.seed = seed; o.longer = longer; o.beard = fall == Fall::Beard;
            Vec3 p = q[seeds[k]], dir;
            uint32_t v = seeds[k];
            const Vec3 m0 = s.nrm[verts[v]];
            if (fall == Fall::Curls) {                                              // rizo: una bola con su espiral
                o.kind = Stroke::Curl;
                o.radius = small_ * (0.060 + 0.028 * rnd(seed, 2)) * headH;
                o.p.push_back(posed(v, p + m0 * 0.012));
                o.side.push_back(P.head.rotate(m0));
                o.width.push_back(0);
                if (!project(o)) continue;
                out.push_back(std::move(o));
                continue;
            }
            const bool loose = tied && knot && overSkull(p, root, wide) > 0.045;
            const bool line = hairs && !(loose && tail == "suelta");
            o.kind = line ? Stroke::Hair : Stroke::Lock;
            std::vector<Vec3> normal;
            if (spiky) {                                                            // del cráneo a la punta de la malla, y algo más
                overSkull(p, root, wide);
                const Vec3 up = normalized(p - Vec3{0, 0.06, 0.05}), out_ = p - root;
                const double tall = length(out_);
                if (fall == Fall::Crest && (std::fabs(p.x) > 0.10 || tall < 0.10)) continue;       // los lados van rapados
                if (root.y < -0.12 && root.z < 0.33 && !(root.y > -0.22 && std::fabs(root.x) > 0.27)) continue;   // ahí está la cara
                if (root.z < -0.22 || (root.y < 0.06 && root.z < 0.14)) continue;
                Vec3 lean = fall == Fall::Crest ? Vec3{0, 0.25, 0} : fall == Fall::Spikes ? Vec3{0.05, -0.05, 0.10} : Vec3{0.55 * (rnd(seed, 4) - 0.5) + p.x * 0.35, (p.y - 0.10) * 0.6, -0.20 + 0.3 * rnd(seed, 6)};
                lean = lean - up * dot(lean, up);
                const double reach_ = (fall == Fall::Messy ? 0.10 + 0.6 * tall : 0.06 + tall) * (0.9 + 0.35 * rnd(seed, 3)), sweep = fall == Fall::Messy ? 0.30 : fall == Fall::Spikes ? 0.16 : 0.10;
                const Vec3 back = normalized(lean + Vec3{0, 1e-6, 0});
                const Vec3 start = root - back * (fall == Fall::Messy ? 0.12 : 0.05) - up * 0.01;
                for (int i = 0; i <= 10; ++i) {
                    const double t = i / 10.0;
                    const Vec3 at = start + up * (reach_ * t * (fall == Fall::Messy ? 1.5 - 0.7 * t : 1)) + back * (sweep * t * t + (fall == Fall::Messy ? 0.12 : 0.05) * t);
                    o.p.push_back(posed(v, at));
                    o.side.push_back(P.head.rotate(normalized(cross(normalized(up + back * t), Vec3{0.3, -1, 0.2}))));
                    normal.push_back(P.head.rotate(up));
                }
            } else {
                const double most = line ? (fall == Fall::Beard ? 0.15 : fall == Fall::Shaved ? 0.055 : loose ? 0.32 : 0.62) : loose ? 1.6 : longer ? 1.7 : fall == Fall::Front ? 0.50 : 0.62;
                const double step = fall == Fall::Shaved ? 0.012 : 0.03, far_ = most * (0.75 + 0.5 * rnd(seed, 2)), lift = line || longer || loose ? 0.010 : 0.022 + 0.020 * rnd(seed, 3), stray = line ? 0.05 : 0.18;
                for (double gone = 0; gone < far_; gone += step) {
                    if (!nearest(p, v)) break;
                    const Vec3 m = s.nrm[verts[v]];
                    p = p - m * dot(p - q[v], m);                                   // de vuelta a la superficie
                    if (line && tied && knot && !loose) { const Vec3 e = tieFor(p) - p; if (dot(e, e) < 0.09 * 0.09) break; }
                    Vec3 f = flow(p, m, loose, seed) + Vec3{stray * (rnd(seed, 4) - 0.5), stray * (rnd(seed, 6) - 0.5), 0};
                    f = f - m * dot(f, m);
                    if (length(f) < 0.03) break;
                    f = normalized(f);
                    if (!o.p.empty() && dot(f, dir) < 0.2) break;                    // la corriente se da la vuelta
                    dir = o.p.empty() ? f : normalized(dir * 0.55 + f * 0.45);
                    const double t = gone / far_;
                    o.p.push_back(posed(v, p + m * (lift * t * (1 + t))));            // de reposo a la escena, como la malla
                    o.side.push_back(P.head.rotate(normalized(cross(dir, m))));
                    normal.push_back(P.head.rotate(m));
                    p = p + dir * step;
                }
            }
            if (o.p.size() < (loose && !line ? 9 : 4)) continue;
            // La malla tiene bultos: el mechón es una curva limpia.
            if (!spiky) { calm(o.p, longer || loose ? 14 : 6); calm(o.side, longer || loose ? 20 : 10); }
            for (Vec3& v3 : o.side) v3 = normalized(v3);
            if (o.kind == Stroke::Lock && !spiky) {                                  // la punta se escapa un poco del volumen
                const Vec3 last = normalized(o.p.back() - o.p[o.p.size() - 3]);
                for (int e = 1; e <= 2; ++e) { o.p.push_back(o.p.back() + (last + normal.back() * (longer || loose ? 0.05 : 0.30) + Vec3{0, 0, -0.12}) * (0.03 * headH * (0.8 + 0.5 * rnd(seed, 7)))); o.side.push_back(o.side.back()); }
            }
            if (fall == Fall::Beard && o.p.size() > 4) { const Vec3 last = normalized(o.p.back() - o.p[o.p.size() - 3]); o.p.push_back(o.p.back() + last * (0.03 * headH)); o.side.push_back(o.side.back()); }
            // Uno de cada cinco es fino: rompe la repetición.
            o.thin = o.kind == Stroke::Lock && !spiky && seed % 5 == 4;
            const double w = (fall == Fall::Messy ? 0.23 : spiky ? 0.17 : loose ? 0.13 : 0.19) * small_ * headH * (0.8 + 0.45 * rnd(seed, 8)) * (o.thin ? 0.42 : 1);
            for (size_t i = 0; i < o.p.size(); ++i) {
                const double t = double(i) / double(o.p.size() - 1), knee = spiky ? 0.30 : 0.55;
                o.width.push_back(o.kind == Stroke::Hair ? 0 : w * std::min(1.0, 0.25 + 0.75 * t / 0.18) * (t < knee ? 1 : pow34((1 - t) / (1 - knee))) * (1 + 0.10 * det::sin(t * 9 + seed)));
            }
            if (!project(o)) continue;
            if (o.thin) o.order -= 0.03 * headH;                                    // va por encima de sus vecinos
            out.push_back(std::move(o));
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const Lock& a, const Lock& c) { return a.order > c.order; });
}
// De la escena a la imagen. Falso si pasa por detrás de la cámara.
bool project(Lock& o) const {
    double z = 0, least = 1e9;
    const size_t m = o.p.size();
    for (size_t i = 0; i < m; ++i) {
        const double away = awayOf(o.p[i]);
        if (!cam_.ortho && away < cam_.nearZ) return false;
        const Pt c = onScreen(o.p[i]);
        Pt h;
        if (o.width[i] > 0 && m > 1) {
            h = (onScreen(o.p[i] + o.side[i] * (o.width[i] / 2)) - onScreen(o.p[i] - o.side[i] * (o.width[i] / 2))) * 0.5;
            const Pt d = unit(onScreen(o.p[std::min(i + 1, m - 1)]) - onScreen(o.p[i ? i - 1 : 0])), nn{-d.y, d.x};
            const double have = dot(h, nn), want = o.width[i] * scale_ / (cam_.ortho ? 1 : away) * 0.18;     // de canto no llega a desaparecer
            if (std::fabs(have) < want) h = nn * (have < 0 ? -want : want);
        }
        o.mid.push_back(c); o.l.push_back(c + h); o.r.push_back(c - h); o.away.push_back(away);
        least = std::min(least, away); z += away;
    }
    o.order = 0.5 * least + 0.5 * z / double(m);
    return true;
}
// Qué tramos tapa la propia cabeza. Se decide a lo largo del mechón, no píxel a píxel: así su borde nunca sale dentado.
void uncover(const Band& b, const Person& P, std::vector<Lock>& locks) const {
    const double headH = P.skin->skin->face.unit;
    for (Lock& k : locks) {
        k.seen.assign(k.mid.size(), 1);
        for (size_t m = 0; m < k.mid.size(); ++m) {
            const int x = int(std::floor(k.mid[m].x)), y = int(std::floor(k.mid[m].y));
            if (x < 0 || y < 0 || x >= W_ || y >= H_) continue;
            const size_t i = px(x, y);
            if (b.tri[i] == kNone) continue;
            const Piece& q = pieceAt(b, i);
            if (q.group != P.base) continue;
            const double slack = isHair(q.look) ? (k.kind == Stroke::Hair ? 0.05 : 0.09) : q.look.paint.body ? 0.05 : 0.16;
            k.seen[m] = k.away[m] < dist(b.depth[i]) + slack * headH;
        }
        // Un hueco suelto entre dos tramos visibles es ruido.
        for (size_t m = 1; m + 1 < k.seen.size(); ++m) if (!k.seen[m] && k.seen[m - 1] && k.seen[m + 1]) k.seen[m] = 1;
        for (size_t m = 1; m + 1 < k.seen.size(); ++m) if (k.seen[m] && !k.seen[m - 1] && !k.seen[m + 1]) k.seen[m] = 0;
        if (k.kind != Stroke::Lock) continue;
        // Queda el tramo visible más largo, y donde se corta acaba en punta.
        const size_t n = k.seen.size();
        size_t from = 0, to = 0;
        for (size_t i = 0; i < n;) {
            size_t e = i;
            while (e < n && k.seen[e]) ++e;
            if (e - i > to - from) { from = i; to = e; }
            i = std::max(e, i + 1);
        }
        if (from > 0) from -= std::min<size_t>(from, 2);          // la raíz se mete bajo el pelo de delante
        if (to - from < std::max<size_t>(4, n * 2 / 5)) { k.mid.clear(); continue; }
        const double run = double(to - from - 1);
        for (size_t i = from; i < to; ++i) {
            const double t = double(i - from) / run;
            const double thin = (to < n && t > 0.5 ? pow34((1 - t) / 0.5) : 1) * (from > 0 && t < 0.3 ? 0.5 + 0.5 * pow34(t / 0.3) : 1);
            k.l[i] = k.mid[i] + (k.l[i] - k.mid[i]) * thin;
            k.r[i] = k.mid[i] + (k.r[i] - k.mid[i]) * thin;
        }
        const auto cut = [&](auto& v) { v.erase(v.begin() + long(to), v.end()); v.erase(v.begin(), v.begin() + long(from)); };
        std::fill(k.seen.begin(), k.seen.end(), char(1));
        cut(k.l); cut(k.r); cut(k.mid); cut(k.away); cut(k.seen);
    }
    locks.erase(std::remove_if(locks.begin(), locks.end(), [](const Lock& k) { return k.mid.empty(); }), locks.end());
}
Clip2 overLock(const Band& b, const Person& P, const Lock& k, bool shadow) const {
    const double headH = P.skin->skin->face.unit;
    return [this, &b, &P, &k, headH, shadow](int x, int y) {
        const size_t i = px(x, y);
        size_t near_ = 0;
        double best = 1e18;
        for (size_t m = 0; m < k.mid.size(); ++m) { const Pt e = k.mid[m] - Pt{double(x), double(y)}; const double d = dot(e, e); if (d < best) { best = d; near_ = m; } }
        if (!k.seen[near_]) return false;
        if (b.tri[i] == kNone) return !shadow;
        const Piece& q = pieceAt(b, i);
        if (q.group == P.base && k.kind == Stroke::Hair && !k.beard) return isHair(q.look);       // ni en la oreja ni en la cara
        if (q.group == P.base) return shadow ? q.look.paint.body != nullptr : (q.look.paint.body && k.away[near_] < dist(b.depth[i]) + (0.14 + 0.5 * std::clamp((24 - P.yaw) / 8, 0.0, 1.0)) * headH) || isHair(q.look) || k.away[near_] < dist(b.depth[i]) + 0.16 * headH;
        return !shadow && k.away[near_] < dist(b.depth[i]) + 0.04 * headH;
    };
}
Path2 circle(Pt c, double r) const {
    Path2 p;
    for (int i = 0; i < 20; ++i) { const auto [sn, cs] = det::sincos(2 * kPi * i / 20); p.push_back(c + Pt{cs * r, sn * r}); }
    return p;
}
void hairShadow(const Band& b, Canvas& cv, const Person& P, const std::vector<Lock>& locks) const {
    const Pt off = light2_ * (-P.headPx * 0.030);
    const Color c = aired(dusk(P.body->color("piel"), true), P.away);
    for (const Lock& k : locks) {
        if (k.kind == Stroke::Hair) continue;
        Path2 p;
        if (k.kind == Stroke::Curl) p = circle(k.mid[0], k.radius * scale_ / (cam_.ortho ? 1 : k.away[0]));
        else { p = k.l; p.insert(p.end(), k.r.rbegin(), k.r.rend()); }
        for (Pt& q : p) q = q + off;
        cv.fill({p}, c, 1, overLock(b, P, k, true));
    }
}
void drawLocks(const Band& b, Canvas& cv, const Person& P, const std::vector<Lock>& locks) const {
    const double H = P.headPx, line = std::max(H * 0.0085, 0.40 * ss_);
    const auto tint = [&](Color c) { return aired(c, P.away); };
    const Color own = P.body->color("pelo"), base = pen() ? st_.paper : own;
    const int sum = own.r + own.g + own.b;
    const bool black = sum < 150;                                    // en un pelo negro, la línea oscura no se vería
    const Color fill = tint(base), dark = tint(pen() ? mixed(st_.paper, st_.ink, 0.16) : scaled(own, 0.55, 0.52, 0.60)), light = tint(pen() ? st_.paper : mixed(own, black ? Color{150, 170, 215} : Color{255, 214, 170}, 0.30));
    const Color ink = tint(black && !pen() ? Color{8, 8, 14} : st_.ink), soft = tint(pen() ? st_.ink : black ? mixed(own, {120, 135, 180}, 0.35) : scaled(own, 0.45, 0.42, 0.48));
    const int strands = pen() ? std::clamp(int(3 + 7 * (1 - sum / 765.0)), 2, 9) : 2;
    for (const Lock& k : locks) {
        const Clip2 clip = overLock(b, P, k, false);
        const size_t n = k.mid.size();
        if (k.kind == Stroke::Hair) {                                 // línea suelta, solo por sus tramos visibles
            for (size_t i = 0; i < n;) {
                if (!k.seen[i]) { ++i; continue; }
                size_t e = i;
                while (e < n && k.seen[e]) ++e;
                if (e - i > 3) {
                    const Path2 m = curveThrough(Path2(k.mid.begin() + long(i), k.mid.begin() + long(e)), 3);
                    const bool shine = !pen() && k.seed % 6 == 0;
                    cv.stroke(m, taper(m.size(), line * (shine ? 2.4 : 0.9 + 0.5 * rnd(k.seed, 33)), 0.35, 0.6), shine ? light : soft, 1, clip);
                }
                i = e;
            }
            continue;
        }
        if (k.kind == Stroke::Curl) {
            if (!k.seen[0]) continue;
            const Pt c = k.mid[0];
            const double r = k.radius * scale_ / (cam_.ortho ? 1 : k.away[0]), turn = 2 * kPi * rnd(k.seed, 34);
            cv.fill({circle(c, r)}, fill, 1, clip);
            const Clip2 inside = [&](int x, int y) { const Pt e = Pt{x + 0.5, y + 0.5} - c; return dot(e, e) < r * r && clip(x, y); };
            Path2 moon = circle(c, r * 1.02);
            Path2 bite = circle(c + light2_ * (r * 0.42), r * 1.02);
            std::reverse(bite.begin(), bite.end());
            const Clip2 shade = [&](int x, int y) { const Pt e = Pt{x + 0.5, y + 0.5} - c - light2_ * (r * 0.42); return dot(e, e) > r * r && inside(x, y); };
            cv.fill({moon}, dark, 1, shade);
            const auto arc = [&](double r0, double r1, double from, double sweep, double w, Color col) {
                Path2 q;
                for (int i = 0; i <= 16; ++i) { const double t = i / 16.0; const auto [sn, cs] = det::sincos(from + sweep * t); q.push_back(c + Pt{cs, sn} * (r0 + (r1 - r0) * t)); }
                cv.stroke(q, taper(q.size(), w, 0.3, 0.5), col, 1, clip);
            };
            arc(r, r, turn, 4.6, line * 1.25, ink);
            if (!rs_.draft) arc(r * 0.72, r * 0.18, turn + 2.2, 5.2, line * 0.9, soft);
            if (!pen() && k.seed % 3 == 0) arc(r * 0.62, r * 0.62, det::atan2(light2_.y, light2_.x) - 0.5, 1.0, line * 1.8, light);
            continue;
        }
        Path2 p = k.l;
        p.insert(p.end(), k.r.rbegin(), k.r.rend());
        cv.fill({p}, fill, 1, clip);
        const bool left = dot(k.l[n / 2] - k.r[n / 2], light2_) < 0;       // el borde que da la espalda a la luz
        const Path2 &shady = left ? k.l : k.r, &sunny = left ? k.r : k.l;
        if (!k.thin) {
            Path2 q = shady;
            for (size_t i = n; i-- > 0;) { const double t = double(i) / double(n - 1); q.push_back(shady[i] + (sunny[i] - shady[i]) * (0.10 + 0.34 * t + 0.09 * det::sin(t * 9 + k.seed))); }
            cv.fill({q}, dark, 1, clip);
        }
        if (k.seed % 3 && !pen()) {                                       // brillo: una pincelada clara cerca de la raíz
            const double t0 = (k.longer ? 0.10 : 0.30) + 0.08 * rnd(k.seed, 31), t1 = t0 + 0.18 + 0.08 * rnd(k.seed, 32);
            Path2 m;
            for (size_t i = size_t(t0 * double(n)); i <= size_t(t1 * double(n)) && i < n; ++i) m.push_back(sunny[i] + (shady[i] - sunny[i]) * 0.34);
            if (m.size() > 2) { m = curveThrough(m, 3); cv.stroke(m, taper(m.size(), length(k.l[n / 3] - k.r[n / 3]) * 0.14, 0.5, 0.5), light, 1, clip); }
        }
        for (const Path2* e : {&k.l, &k.r}) {
            std::vector<double> w(n);
            for (size_t i = 0; i < n; ++i) { const double t = double(i) / double(n - 1); w[i] = line * (e == &shady ? 1.35 : 0.9) * (k.thin ? 0.8 : 1) * std::clamp((t - 0.06) / 0.35, 0.0, 1.0) * (t > 0.93 ? 0.7 : 1); }
            cv.stroke(*e, w, black && !pen() && e == &sunny ? soft : ink, 1, clip);
        }
        if (rs_.draft || k.thin) continue;
        for (int i = 0; i < strands; ++i) {
            const double at = pen() ? (i + 0.6 + 0.5 * (rnd(k.seed, 40 + i) - 0.5)) / (strands + 0.4) : 0.35 + 0.3 * i + 0.1 * (rnd(k.seed, 40 + i) - 0.5);
            Path2 m;
            for (size_t j = size_t((0.20 + 0.25 * rnd(k.seed, 52 + i)) * double(n)); j < size_t((0.72 + 0.2 * rnd(k.seed, 64 + i)) * double(n)) && j < n; ++j) m.push_back(k.l[j] + (k.r[j] - k.l[j]) * at);
            if (m.size() > 3) cv.stroke(m, taper(m.size(), line * 0.75, 0.5, 0.5), pen() ? ink : soft, 0.8, clip);
        }
    }
}
// ---- Pliegues: salen de donde la ropa se dobla, según la pose
void folds(const Band& b, Canvas& cv, const Person& P) const {
    const auto joint = [&](const std::string& n, Pt& p, double& z) {
        const auto it = P.joint.find(n);
        if (it == P.joint.end()) return false;
        z = awayOf(it->second);
        if (!cam_.ortho && z < cam_.nearZ) return false;
        p = onScreen(it->second);
        return true;
    };
    const auto cloth = [&](Pt p, double z, double tol) -> uint32_t {
        const int x = int(std::floor(p.x)), y = int(std::floor(p.y));
        if (x < 0 || y < 0 || x >= W_ || y >= H_) return 0;
        const size_t i = px(x, y);
        if (b.tri[i] == kNone) return 0;
        const Piece& q = pieceAt(b, i);
        const Pattern t = q.look.pattern;
        if (q.group != P.base || !q.skin || q.hard || q.look.paint.body || t == Pattern::Hair || t == Pattern::Curls || t == Pattern::Mail || t == Pattern::Feathers || q.look.shine > 0.55) return 0;
        return std::fabs(dist(b.depth[i]) - z) < tol ? q.surface : 0;
    };
    const double H = P.headPx * 7.3, thick = std::min(2.6 * u_, H * 0.0032);          // H: estatura en la imagen
    const auto fold = [&](Pt a, Pt m, Pt c, double w, uint32_t id, double z, double shade) {
        const Path2 q = curveThrough({a, m, c}, 10);
        const Clip2 clip = [&, id, z](int x, int y) { const size_t i = px(x, y); return b.tri[i] != kNone && pieceAt(b, i).surface == id && std::fabs(dist(b.depth[i]) - z) < 0.15; };
        w = std::max(w, 0.4 * ss_);
        if (shade > 0) {
            Path2 t = q;
            for (Pt& v : t) v = v - light2_ * (w * 1.1);
            const int x = std::clamp(int(q[q.size() / 3].x), 0, W_ - 1), y = std::clamp(int(q[q.size() / 3].y), 0, H_ - 1);
            const size_t i = px(x, y);
            if (b.tri[i] != kNone) cv.stroke(t, taper(t.size(), w * shade, 0.3, 0.8), aired(dusk(pen() ? st_.paper : pieceAt(b, i).look.color, false), z), 1, clip);
        }
        cv.stroke(q, taper(q.size(), w, 0.12, 0.85), aired(st_.ink, z), 1, clip);
    };
    const auto reach = [&](Pt p, Pt d, uint32_t id, double z, double most) {
        double r = 0;
        while (r < most) {
            const Pt q = p + d * (r + ss_);
            const int x = int(std::floor(q.x)), y = int(std::floor(q.y));
            if (x < 0 || y < 0 || x >= W_ || y >= H_) break;
            const size_t i = px(x, y);
            if (b.tri[i] == kNone || pieceAt(b, i).surface != id || std::fabs(dist(b.depth[i]) - z) > 0.2) break;
            r += ss_;
        }
        return r;
    };
    int seed = int(P.root);
    {   // Cintura: la tela suelta se junta hacia los lados, encima del cinturón o del bajo.
        Pt hip, neck;
        double zh, zn;
        if (joint("cadera", hip, zh) && joint("cuello", neck, zn) && length(neck - hip) > H * 0.12) {
            const Pt up = unit(neck - hip), sd{-up.y, up.x};
            const double long_ = length(neck - hip);
            for (int i = 0; i < 6; ++i) {
                const double g = i & 1 ? 1 : -1, at = 0.20 + 0.085 * (i / 2) + 0.05 * rnd(seed, 80 + i);
                const Pt c = hip + up * (long_ * at);
                const double z = zh + (zn - zh) * at;
                const uint32_t id = cloth(c, z, 0.30);
                if (!id) continue;
                const double q = reach(c, sd * g, id, z, H * 0.14);
                if (q < H * 0.02) continue;
                const Pt st = c + sd * (g * q * 0.97);
                const double l = q * (0.62 - 0.12 * (i / 2)) * (0.75 + 0.5 * rnd(seed, 90 + i));
                fold(st, st - sd * (g * l * 0.5) - up * (l * 0.10), st - sd * (g * l) + up * (l * (0.10 + 0.25 * rnd(seed, 95 + i))), thick * (0.85 - 0.12 * (i / 2)), id, z, 2.0);
            }
        }
    }
    for (const char* e : {"_izq", "_der"})
        for (const bool leg : {false, true}) {
            const std::string s(e);
            Pt a, m, c;
            double za, zm, zc;
            if (!joint((leg ? "muslo" : "brazo") + s, a, za) || !joint((leg ? "pantorrilla" : "antebrazo") + s, m, zm) || !joint((leg ? "pie" : "mano") + s, c, zc)) continue;
            ++seed;
            const Pt d1 = unit(a - m), d2 = unit(c - m), sum = d1 + d2;
            if (const uint32_t id = cloth(m, zm, leg ? 0.2 : 0.11)) {
                Pt in = length(sum) < 0.15 ? Pt{-d1.y, d1.x} : unit(sum);
                const double r = reach(m, in, id, zm, H * 0.09), r2 = reach(m, in * -1, id, zm, H * 0.09);
                const double straight = std::clamp((dot(d1, d2) + 0.95) / 0.25, 0.0, 1.0);      // un brazo casi recto no arruga el codo
                if (straight > 0 && (r > 5 * u_ || r > H * 0.012)) {
                    const Pt from = m + in * (r * 0.99);
                    const double bend = std::clamp((dot(d1, d2) + 1) * 1.1, 0.35, 1.0), w = thick * (leg ? 1.1 : 1) * (0.7 + 0.4 * bend) * (0.5 + 0.5 * straight);
                    const double facing = std::min(length(a - m), length(c - m)) / (H * (leg ? 0.20 : 0.14));   // de frente a la cámara, casi sin pliegues
                    const int count = facing < 0.35 ? 0 : facing < 0.65 || dot(d1, d2) > 0.6 ? 1 : 3;
                    for (int i = 0; i < count; ++i) {
                        const Pt d = i == 0 ? d1 : i == 1 ? d2 : unit(d1 - in * 0.2);
                        const double l = (i == 0 ? 1.05 : i == 1 ? 1.0 : 0.8) * (r + r2) * 0.62 * (0.8 + 0.4 * rnd(seed, i)) * (0.35 + 0.65 * straight);
                        const Pt st = from + d * (r * 0.18 * i - r * 0.05);
                        fold(st, st + (d * 0.55 - in * 0.38) * (l * 0.55), st + (d * 0.80 - in * 0.80) * l, w * (1 - 0.18 * i), id, zm, bend > 0.5 ? 3.2 : 0);
                    }
                    if (leg) for (int i = 0; i < 2; ++i) {
                        const Pt st = m - in * (r2 * 0.92) + d2 * (r * (0.55 + 0.5 * i));
                        fold(st, st + (in * 0.5 + d2 * 0.22) * (r * 0.7), st + (in * 0.95 + d2 * 0.55) * r, w * 0.6, id, zm, 0);
                    }
                }
            }
            // Bajos: tela acumulada en la muñeca o el tobillo.
            const Pt h = m + (c - m) * (leg ? 0.86 : 0.80);
            const double zh = zm + (zc - zm) * 0.85;
            if (const uint32_t id = cloth(h, zh, 0.15); id && length(c - m) > H * (leg ? 0.12 : 0.085)) {
                const Pt ax = unit(c - m), sd{-ax.y, ax.x};
                const double wide = H * (leg ? 0.055 : 0.040), r1 = reach(h, sd, id, zh, wide), r2 = reach(h, sd * -1, id, zh, wide);
                if (std::max(r1, r2) < wide * 0.99) 
                for (int i = 0; i < 3; ++i) {
                    const double g = i & 1 ? 1 : -1, q = i & 1 ? r1 : r2;
                    const Pt st = h + sd * (g * q * 0.98) - ax * (q * (0.15 + 0.55 * i));
                    fold(st, st + (sd * (-g * 0.7) + ax * 0.30) * q, st + (sd * (-g * 1.25) + ax * 0.18) * q, thick * 0.72, id, zh, 2.2);
                }
            }
            if (!leg) {                                                            // axila
                const Pt dn = unit(m - a), A = a + (m - a) * 0.16;
                Pt torso, hipAt, sd{-dn.y, dn.x};
                double zt;
                const uint32_t id = cloth(A, za, 0.12);
                if (const uint32_t top = cloth(a, za, 0.12); top && joint("cuello", torso, zt) && joint("cadera", hipAt, zt)) {
                    const Pt down = unit(hipAt - torso);
                    if (dot(dn, down) > 0.75) {                                      // brazo caído: la tela cuelga de la axila hacia el pecho
                        Pt side{-down.y, down.x};
                        if (dot(side, torso - a) < 0) side = side * -1;
                        const Pt st = a + down * (H * 0.052) + side * (H * 0.007);
                        if (dot(side, torso - a) > H * 0.03) for (int i = 0; i < (rnd(seed, 70) > 0.45 ? 2 : 1); ++i) {
                            const double l = H * (0.022 + 0.022 * rnd(seed, 71 + i)), lean = 0.35 + 0.75 * rnd(seed, 73 + i);
                            const Pt s0 = st + down * (i * H * 0.016), e0 = unit(side * lean + down * (1 + 0.5 * i));
                            fold(s0, s0 + e0 * (l * 0.55) - side * (l * 0.10), s0 + e0 * l + side * (l * 0.12), thick * (0.8 - 0.15 * i), top, za, 1.8);
                        }
                    } else if (dot(dn, down) < 0.30) {                               // brazo en alto: se junta sobre el hombro
                        const Pt to = unit(torso - a);
                        for (int i = 0; i < 2; ++i) {
                            const Pt st = a + dn * (H * 0.012) - down * (H * (0.004 - 0.016 * i));
                            fold(st, st + to * (H * 0.018) + down * (H * 0.004), st + to * (H * (0.040 - 0.012 * i)) + down * (H * (0.002 + 0.010 * i)), thick * 0.8, top, za, 1.8);
                        }
                    }
                }
                if (id && joint("torso", torso, zt) && joint("cadera", hipAt, zt) && dot(dn, unit(hipAt - torso)) < 0.80) {     // solo con el brazo levantado
                    if (dot(sd, torso - a) < 0) sd = sd * -1;
                    const double q = reach(A + dn * (H * 0.02), sd, id, za, H * 0.05);
                    const Pt st = a + dn * (H * 0.045) + sd * (q * 0.8);
                    for (int i = 0; i < 3; ++i)
                        fold(st + dn * (i * H * 0.006), st + (sd * (0.5 - 0.35 * i) + dn * (-0.35 + 0.2 * i)) * (H * 0.022), st + (sd * (1.0 - 0.7 * i) + dn * (-1.0 + 0.45 * i)) * (H * 0.040), thick * 0.85, id, za, 2.2);
                }
            } else {                                                                // entrepierna
                Pt o, k2;
                double z2, z3;
                const bool skirt = joint(std::string("pantorrilla") + (s == "_izq" ? "_der" : "_izq"), k2, z3) && joint(std::string("muslo") + (s == "_izq" ? "_der" : "_izq"), o, z2) &&
                                   cloth((a + o) * 0.275 + (m + k2) * 0.225, (za + zm) / 2, 0.35) != 0;    // tela entre los muslos: falda
                if (!skirt && joint(std::string("muslo") + (s == "_izq" ? "_der" : "_izq"), o, z2)) {
                    const Pt cr = (a + o) * 0.5 + Pt{0, H * 0.040};
                    const double zz = std::min(za, z2) - 0.05;
                    if (const uint32_t id = cloth(cr, zz, 0.3))
                        for (int i = 0; i < 3; ++i) {
                            const Pt d = unit(unit(a - cr) + Pt{0, -0.55 + 0.55 * i}), st = cr + d * (H * 0.004);
                            fold(st, st + d * (H * 0.022) + Pt{0, H * 0.003}, st + d * (H * (0.052 - 0.008 * i)), thick * 0.85, id, zz, 2.0);
                        }
                }
            }
        }
    Pt hip, to;
    double zh, zt;
    if (joint("cadera", hip, zh) && joint("torso", to, zt)) {                          // cintura
        const Pt up = unit(to - hip), sd{-up.y, up.x};
        for (int i = 0; i < 4; ++i) {
            const Pt m = hip + up * (H * (0.018 + 0.020 * (i / 2)));
            const uint32_t id = cloth(m, zh, 0.35);
            if (!id) continue;
            const double g = i & 1 ? 1 : -1, q = reach(m, sd * g, id, zh - 0.1, H * 0.10), l = q * (0.75 - 0.15 * (i / 2));
            const Pt st = m + sd * (g * q * 0.99);
            fold(st, st + (sd * (-g * 0.6) + up * 0.10) * l, st + (sd * -g + up * 0.42) * l, thick * 0.8, id, zh - 0.1, 2.4);
        }
    }
}
