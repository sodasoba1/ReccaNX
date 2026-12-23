#ifndef RECCA_PLATFORM_PREVIEW_HPP
#define RECCA_PLATFORM_PREVIEW_HPP

#include "platform/boot.hpp"
#include "platform/worker.hpp"
#include "video/ppu.hpp"

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <tuple>

namespace recca::platform {

// Makes the menu's pictures on a worker thread and keeps them.
class PreviewMaker {
public:
    explicit PreviewMaker(std::function<void()> on_thread_start);
    ~PreviewMaker() { stop_ = true; }

    void set_rom(const PrgRom& prg, const ChrImage& chr);
    // The picture for these options.  nullptr while it is still being made, so
    // ask again later.
    const recca::VideoFrame* find(const BootOptions& options);

private:
    using Key = std::tuple<StartMode, int, int, int, int>;

    PrgRom prg_{};
    ChrImage chr_{};
    std::map<Key, recca::VideoFrame> done_;

    // Shared with the worker while it runs
    bool pending_ = false;
    std::atomic<bool> stop_{false}; // nobody wants this picture any more
    BootOptions wanted_;
    recca::VideoFrame result_;

    Worker worker_; // last member: stops before the data goes away

    static Key key(const BootOptions& options);
    void collect();
};

} // namespace recca::platform

#endif // RECCA_PLATFORM_PREVIEW_HPP
