#include "platform/worker.hpp"

#include <utility>

namespace recca::platform {

namespace {

constexpr std::size_t kStackSize = 256u * 1024u;

} // namespace

Worker::Worker(const char* name, std::function<void()> job,
               std::function<void()> on_thread_start)
    : job_(std::move(job)), on_thread_start_(std::move(on_thread_start)),
      wake_(SDL_CreateSemaphore(0)), done_(SDL_CreateSemaphore(0)) {
    if (wake_ != nullptr && done_ != nullptr) {
        thread_ = SDL_CreateThreadWithStackSize(thread_main, name, kStackSize, this);
    }
}

Worker::~Worker() {
    if (thread_ != nullptr) {
        wait();
        quit_ = true;
        SDL_SemPost(wake_);
        SDL_WaitThread(thread_, nullptr);
    }
    SDL_DestroySemaphore(wake_);
    SDL_DestroySemaphore(done_);
}

void Worker::start() {
    if (thread_ == nullptr) {
        job_();
        return;
    }
    wait();
    busy_ = true;
    SDL_SemPost(wake_);
}

void Worker::wait() {
    if (busy_) {
        SDL_SemWait(done_);
        busy_ = false;
    }
}

bool Worker::finished() {
    if (busy_ && SDL_SemTryWait(done_) == 0) {
        busy_ = false;
    }
    return !busy_;
}

int Worker::thread_main(void* self) {
    Worker& worker = *static_cast<Worker*>(self);
    if (worker.on_thread_start_) {
        worker.on_thread_start_();
    }
    for (;;) {
        SDL_SemWait(worker.wake_);
        if (worker.quit_) {
            return 0;
        }
        worker.job_();
        SDL_SemPost(worker.done_);
    }
}

} // namespace recca::platform
