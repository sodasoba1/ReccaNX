#include "platform/preview.hpp"

#include <utility>

namespace recca::platform {

PreviewMaker::PreviewMaker(std::function<void()> on_thread_start)
    : worker_("preview", [this] {
          result_ = make_preview(prg_, chr_, wanted_, [this] { return !stop_; });
      },
              std::move(on_thread_start)) {}

PreviewMaker::Key PreviewMaker::key(const BootOptions& options) {
    return {options.mode, options.mode == StartMode::kNormal ? options.stage
                : options.mode == StartMode::kRandom ? static_cast<int>(options.random) : 0,
            options.mode == StartMode::kBossPractice ? options.boss : -options.unused_enemy,
            options.mode == StartMode::kNormal ? options.part : 0,
            stage_part(options) != nullptr || options.mode == StartMode::kBossPractice
                ? options.option : 0};
}

void PreviewMaker::collect() {
    if (pending_) {
        if (!stop_.exchange(false)) {
            done_[key(wanted_)] = std::move(result_);
        }
        pending_ = false;
    }
}

void PreviewMaker::set_rom(const PrgRom& prg, const ChrImage& chr) {
    stop_ = true;
    worker_.wait();
    stop_ = false;
    pending_ = false;
    done_.clear();
    prg_ = prg;
    chr_ = chr;
}

const recca::VideoFrame* PreviewMaker::find(const BootOptions& options) {
    if (!worker_.finished()) {
        if (pending_ && key(options) != key(wanted_)) {
            stop_ = true;
        }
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
