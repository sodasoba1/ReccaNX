#include "platform/sound_names.hpp"

namespace recca::platform {

const char* stereo_name(StereoMix value) {
    switch (value) {
    case StereoMix::kOff: return "OFF";
    case StereoMix::kSoft: return "SOFT";
    case StereoMix::kWide: return "WIDE";
    case StereoMix::kPins: return "CHIP PINS";
    case StereoMix::kCount: break;
    }
    return "?";
}

const char* output_name(OutputStage value) {
    switch (value) {
    case OutputStage::kClean: return "PRO SOUND";
    case OutputStage::kFamicom: return "FAMICOM";
    case OutputStage::kNes: return "NES";
    case OutputStage::kCount: break;
    }
    return "?";
}

std::string strength(int value) {
    return value == 0 ? "OFF" : std::to_string(value);
}

} // namespace recca::platform
