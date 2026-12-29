// Miniaturas de la biblioteca: se dibujan en segundo plano y se guardan en la carpeta de caché.
#pragma once
#include <gtk/gtk.h>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include "shelf.hpp"
class Thumbs {
public:
    struct Job {
        std::string ref;
        std::shared_ptr<const comic::Comic::Person> person;     // del cómic: no se guarda en disco
    };
    static constexpr int kSize = 176;
    explicit Thumbs(art::Library lib) : lib_(std::move(lib)), thread_([this] { loop(); }) {}
    ~Thumbs();
    void setStyle(const std::string& name);                      // al cambiar, se olvidan todas
    GdkTexture* find(const std::string& ref) const;
    void forget(const std::string& ref);
    void want(std::vector<Job> jobs);                            // sustituye a lo que faltaba por hacer
    std::function<void(const std::string&, GdkTexture*)> ready;  // en el hilo de la ventana
private:
    void loop();
    void deliver(unsigned round, const std::string& ref, art::Image im);
    art::Library lib_;
    std::map<std::string, GdkTexture*> done_;
    std::string name_;
    std::mutex lock_;
    std::condition_variable wake_;
    std::deque<Job> jobs_;
    art::Style style_;
    art::Json styleJson_;
    unsigned round_ = 0;                                         // cambia con el estilo
    std::atomic<bool> quit_{false};
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
    std::thread thread_;
};
