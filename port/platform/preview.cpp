#include "platform/preview.hpp"

#include <utility>

namespace recca::platform {

PreviewMaker::PreviewMaker(std::function<void()> on_thread_start)
    : worker_("preview", [this] { result_ = make_preview(prg_, chr_, wanted_); },
              std::move(on_thread_start)) {}

PreviewMaker::Key PreviewMaker::key(const BootOptions& options) {
    return {options.mode, options.mode == StartMode::kNormal ? options.stage : 0,
            options.mode == StartMode::kBossPractice ? options.boss : -options.unused_enemy};
}

void PreviewMaker::collect() {
    if (pending_) {
        done_[key(wanted_)] = std::move(result_);
        pending_ = false;
    }
}

void PreviewMaker::set_rom(const PrgRom& prg, const ChrImage& chr) {
    worker_.wait();
    pending_ = false;
    done_.clear();
    prg_ = prg;
    chr_ = chr;
}

const recca::VideoFrame* PreviewMaker::find(const BootOptions& options) {
    if (!worker_.finished()) {
        return nullptr;
    }
    collect();
    const auto found = done_.find(key(options));
    if (found != done_.end()) {
        return &found->second;
    }
    wanted_ = options;
    pending_ = true;
    worker_.start();
    return nullptr;
}

} // namespace recca::platform
