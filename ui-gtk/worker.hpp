// Hilo de dibujo: la ventana nunca espera al render. Solo se conserva la petición más reciente.
#pragma once
#include <gtk/gtk.h>
#include <atomic>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
template <class T>
class Worker {
public:
    using Cancelled = std::function<bool()>;
    using Job = std::function<std::optional<T>(const Cancelled&)>;   // vacío: se abandonó
    using Done = std::function<void(T)>;
    Worker() : thread_([this] { loop(); }) {}
    ~Worker() { stop(); }
    void stop() {
        { const std::lock_guard<std::mutex> g(lock_); quit_ = true; ++version_; }
        wake_.notify_one();
        if (thread_.joinable()) thread_.join();
        *alive_ = false;                    // lo ya hecho pero sin entregar se tira
    }
    // keep: una petición nueva no la interrumpe. Es para las imágenes rápidas de un
    // movimiento: si se abandonaran a medias, no se vería nada hasta parar el ratón.
    void submit(Job job, Done done, bool keep) {
        { const std::lock_guard<std::mutex> g(lock_); pending_ = {std::move(job), std::move(done), ++version_, keep}; }
        wake_.notify_one();
    }
private:
    struct Item { Job job; Done done; unsigned version = 0; bool keep = false; };
    struct Result { Done done; T value; std::shared_ptr<bool> alive; };
    void loop() {
        for (;;) {
            Item it;
            {
                std::unique_lock<std::mutex> g(lock_);
                wake_.wait(g, [&] { return quit_ || pending_.job; });
                if (quit_) return;
                it = std::move(pending_);
                pending_ = {};
            }
            const Cancelled stale = [&] { return quit_ || (!it.keep && version_ != it.version); };
            std::optional<T> made;
            try { made = it.job(stale); } catch (const std::exception& e) { g_warning("render: %s", e.what()); }
            if (stale() || !made) continue;
            g_idle_add_full(G_PRIORITY_DEFAULT_IDLE, [](gpointer p) -> gboolean {
                auto* r = static_cast<Result*>(p);
                if (*r->alive) r->done(std::move(r->value));
                return G_SOURCE_REMOVE;
            }, new Result{std::move(it.done), std::move(*made), alive_}, [](gpointer p) { delete static_cast<Result*>(p); });
        }
    }
    Item pending_;
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);     // solo se mira en el hilo de la ventana
    std::atomic<unsigned> version_{0};
    std::atomic<bool> quit_{false};
    std::mutex lock_;
    std::condition_variable wake_;
    std::thread thread_;
};
