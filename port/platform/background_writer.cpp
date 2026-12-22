#include "platform/background_writer.hpp"

#include <utility>

namespace recca::platform {

BackgroundWriter::BackgroundWriter() : thread_([this] { run(); }) {}

BackgroundWriter::~BackgroundWriter() {
    {
        const std::lock_guard<std::mutex> guard(lock_);
        quit_ = true;
    }
    wake_.notify_one();
    thread_.join();
}

void BackgroundWriter::post(std::function<void()> task) {
    {
        const std::lock_guard<std::mutex> guard(lock_);
        tasks_.push_back(std::move(task));
    }
    wake_.notify_one();
}

void BackgroundWriter::run() {
    for (;;) {
        std::vector<std::function<void()>> tasks;
        bool quit = false;
        {
            std::unique_lock<std::mutex> guard(lock_);
            wake_.wait(guard, [this] { return quit_ || !tasks_.empty(); });
            tasks.swap(tasks_);
            quit = quit_;
        }
        for (const std::function<void()>& task : tasks) {
            task();
        }
        if (quit) {
            return; // nothing can be posted any more
        }
    }
}

} // namespace recca::platform
