#ifndef RECCA_PLATFORM_WORKER_HPP
#define RECCA_PLATFORM_WORKER_HPP

#include <SDL.h>

#include <functional>

namespace recca::platform {

// One helper thread that runs one job at a time.  start() hands over the job
// given to the constructor and wait() blocks until it is done, so the caller
// owns all shared data outside the start()..wait() window.  Without a thread
// (creation failed) start() runs the job itself.
class Worker {
public:
    // on_thread_start runs once on the new thread (for example to pick a core).
    Worker(const char* name, std::function<void()> job,
           std::function<void()> on_thread_start);
    ~Worker();
    Worker(const Worker&) = delete;
    Worker& operator=(const Worker&) = delete;

    void start();
    void wait();
    // Like wait(), but only reports whether the job is done.
    bool finished();
    bool threaded() const { return thread_ != nullptr; }

private:
    std::function<void()> job_;
    std::function<void()> on_thread_start_;
    SDL_sem* wake_ = nullptr;
    SDL_sem* done_ = nullptr;
    SDL_Thread* thread_ = nullptr;
    bool busy_ = false;
    bool quit_ = false;

    static int thread_main(void* self);
};

} // namespace recca::platform

#endif // RECCA_PLATFORM_WORKER_HPP
