#include "thumbs.hpp"
#include "app.hpp"
#include <algorithm>
Thumbs::~Thumbs() {
    { const std::lock_guard<std::mutex> g(lock_); quit_ = true; }
    wake_.notify_one();
    if (thread_.joinable()) thread_.join();
    *alive_ = false;                                             // lo que quede por entregar se tira
    for (auto& t : done_) g_object_unref(t.second);
}
void Thumbs::setStyle(const std::string& name) {
    if (name == name_) return;
    name_ = name;
    art::Json j;
    try { j = lib_.load("styles/" + name); } catch (const std::exception&) { j = lib_.load("styles/linea-clara"); }
    {
        const std::lock_guard<std::mutex> g(lock_);
        style_ = art::Style::fromJson(j);
        styleJson_ = std::move(j);
        jobs_.clear();
        ++round_;
    }
    for (auto& t : done_) g_object_unref(t.second);
    done_.clear();
}
GdkTexture* Thumbs::find(const std::string& ref) const { const auto t = done_.find(ref); return t == done_.end() ? nullptr : t->second; }
void Thumbs::forget(const std::string& ref) {
    const auto t = done_.find(ref);
    if (t == done_.end()) return;
    g_object_unref(t->second);
    done_.erase(t);
}
void Thumbs::want(std::vector<Job> jobs) {
    jobs.erase(std::remove_if(jobs.begin(), jobs.end(), [&](const Job& j) { return find(j.ref) != nullptr; }), jobs.end());
    { const std::lock_guard<std::mutex> g(lock_); jobs_.assign(jobs.begin(), jobs.end()); }
    wake_.notify_one();
}
void Thumbs::deliver(unsigned round, const std::string& ref, art::Image im) {
    struct Note { Thumbs* t; std::shared_ptr<bool> alive; unsigned round; std::string ref; art::Image im; };
    g_idle_add_full(G_PRIORITY_DEFAULT_IDLE, [](gpointer p) -> gboolean {
        auto* n = static_cast<Note*>(p);
        if (!*n->alive || n->round != n->t->round_ || n->im.rgb.empty()) return G_SOURCE_REMOVE;
        GBytes* b = g_bytes_new(n->im.rgb.data(), n->im.rgb.size());
        GdkTexture* x = gdk_memory_texture_new(n->im.width, n->im.height, GDK_MEMORY_R8G8B8, b, gsize(n->im.width) * 3);
        g_bytes_unref(b);
        GdkTexture*& at = n->t->done_[n->ref];
        if (at) g_object_unref(at);
        at = x;
        if (n->t->ready) n->t->ready(n->ref, x);
        return G_SOURCE_REMOVE;
    }, new Note{this, alive_, round, ref, std::move(im)}, [](gpointer p) { delete static_cast<Note*>(p); });
}
void Thumbs::loop() {
    const art::fs::path dir = art::pathFromUtf8(g_get_user_cache_dir()) / kAppDir / "miniaturas";
    std::error_code ec;
    art::fs::create_directories(dir, ec);
    for (;;) {
        Job job;
        art::Style style;
        art::Json json;
        unsigned round;
        {
            std::unique_lock<std::mutex> g(lock_);
            wake_.wait(g, [&] { return quit_ || !jobs_.empty(); });
            if (quit_) return;
            job = std::move(jobs_.front());
            jobs_.pop_front();
            style = style_; json = styleJson_; round = round_;
        }
        try {
            art::fs::path file;
            if (!job.person) {
                file = dir / (comic::thumbKey(lib_, job.ref, json, kSize) + ".png");
                if (art::fs::is_regular_file(file, ec)) try {
                    const art::Bitmap b = art::decodeImage(art::readFile(file, size_t(1) << 22));
                    if (b.width == kSize && b.height == kSize) {
                        art::Image im{b.width, b.height, {}};
                        im.rgb.reserve(size_t(kSize) * kSize * 3);
                        for (size_t i = 0; i + 3 < b.rgba.size(); i += 4) im.rgb.insert(im.rgb.end(), b.rgba.begin() + long(i), b.rgba.begin() + long(i) + 3);
                        deliver(round, job.ref, std::move(im));
                        continue;
                    }
                } catch (const std::exception&) {}               // estropeada: se vuelve a dibujar
            }
            const comic::Bench b = job.person ? comic::makeBench(*job.person, "", 1) : comic::makeBench(lib_, job.ref, "", 1);
            art::Image im = comic::thumbnail(b, style, kSize, 1, [this] { return quit_.load(); });
            if (quit_ || im.rgb.empty()) continue;
            if (!file.empty()) {                                 // con otro nombre hasta que esté entera
                art::fs::path part = file;
                part += ".tmp";
                try { art::writeFile(part, art::pngEncode(im, 150)); art::fs::rename(part, file, ec); } catch (const std::exception&) {}
            }
            deliver(round, job.ref, std::move(im));
        } catch (const std::exception& e) { g_warning(tr("miniatura de %s: %s"), job.ref.c_str(), e.what()); }
    }
}
