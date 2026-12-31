#ifndef RECCA_PLATFORM_SOUND_NAMES_HPP
#define RECCA_PLATFORM_SOUND_NAMES_HPP

#include "audio/apu.hpp"
#include "audio/sound_stage.hpp"

#include <string>

namespace recca::platform {

// Settings of the sound, as the menus show them.
const char* stereo_name(StereoMix value);
const char* output_name(OutputStage value);
std::string strength(int value); // 0..kStageMax and for other effects like these

} // namespace recca::platform

#endif // RECCA_PLATFORM_SOUND_NAMES_HPP
