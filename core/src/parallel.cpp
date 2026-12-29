#include "parallel.hpp"
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <exception>
#include <memory>
#include <mutex>
#include <thread>
namespace art {
namespace {
struct Job {
    const std::function<void(size_t)>* f = nullptr;
    size_t n = 0;
    std::atomic<size_t> next{0};
    int places = 0;                  // ayudantes que aún admite; con el candado del grupo
    int busy = 0;                    // ayudantes dentro; ídem
    std::exception_ptr error;        // ídem
    std::condition_variable done;
};
class Pool {
public:
    static Pool& get() { static Pool* p = new Pool; return *p; }   // vive hasta el final del proceso
    int size() const { return helpers_ + 1; }
    void run(Job& job, int most) {
        {
            const std::lock_guard<std::mutex> g(lock_);
            job.places = std::min(most, helpers_);
            jobs_.push_back(&job);
        }
        wake_.notify_all();
        work(job);
        std::unique_lock<std::mutex> g(lock_);
        jobs_.erase(std::remove(jobs_.begin(), jobs_.end(), &job), jobs_.end());
        job.done.wait(g, [&] { return job.busy == 0; });
    }
private:
    Pool() {
        helpers_ = int(std::max(1u, std::thread::hardware_concurrency())) - 1;
        for (int i = 0; i < helpers_; ++i) std::thread([this] { loop(); }).detach();
    }
    void work(Job& j) {
        try { for (size_t i; (i = j.next++) < j.n;) (*j.f)(i); }
        catch (...) {
            j.next = j.n;
            const std::lock_guard<std::mutex> g(lock_);
            if (!j.error) j.error = std::current_exception();
        }
    }
    void loop() {
        std::unique_lock<std::mutex> g(lock_);
        for (;;) {
            Job* j = nullptr;
            // Lo último pedido primero: suele ser parte de algo que otro espera.
            wake_.wait(g, [&] { for (auto k = jobs_.rbegin(); k != jobs_.rend(); ++k) if ((*k)->places > 0 && (*k)->next < (*k)->n) { j = *k; return true; } return false; });
            --j->places; ++j->busy;
            g.unlock();
            work(*j);
            g.lock();
            ++j->places;
            if (--j->busy == 0) j->done.notify_all();
        }
    }
    int helpers_ = 0;
    std::mutex lock_;
    std::condition_variable wake_;
    std::deque<Job*> jobs_;
};
}  // namespace
void parallel(size_t n, const std::function<void(size_t)>& f, int threads) {
    if (n == 0) return;
    if (n == 1 || threads == 1 || Pool::get().size() == 1) { for (size_t i = 0; i < n; ++i) f(i); return; }
    Job j;
    j.f = &f; j.n = n;
    Pool::get().run(j, int(std::min<size_t>(threads > 0 ? size_t(threads) - 1 : n - 1, n - 1)));
    if (j.error) std::rethrow_exception(j.error);
}
}  // namespace art
