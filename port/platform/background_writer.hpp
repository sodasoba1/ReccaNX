#ifndef RECCA_PLATFORM_BACKGROUND_WRITER_HPP
#define RECCA_PLATFORM_BACKGROUND_WRITER_HPP

#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace recca::platform {

// Does file work on its own thread, in order.  Writing to an SD card can take longer
// than a frame, so nothing on the main thread may wait for it during play.
class BackgroundWriter {
public:
    BackgroundWriter();
    ~BackgroundWriter(); // finishes everything first
    BackgroundWriter(const BackgroundWriter&) = delete;
    BackgroundWriter& operator=(const BackgroundWriter&) = delete;

    // The task owns copies of all it needs.
    void post(std::function<void()> task);

private:
    std::vector<std::function<void()>> tasks_;
    std::mutex lock_;
    std::condition_variable wake_;
    bool quit_ = false;
    std::thread thread_; // last, because it uses the others

    void run();
};

} // namespace recca::platform

#endif // RECCA_PLATFORM_BACKGROUND_WRITER_HPP
