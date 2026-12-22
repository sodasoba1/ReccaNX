#include "audio/sound_stage.hpp"

#include <cmath>

namespace recca {
namespace {

// The share that a one-pole low-pass at a frequency takes from each new sample.
float share(float frequency) {
    return 1.0f - std::exp(-2.0f * 3.14159265f * frequency / 48000.0f);
}

} // namespace

void SoundStage::process(std::vector<float>& stereo, const StageOptions& options) {
    const float high_pass = share(options.output == OutputStage::kNes ? 90.0f : 37.0f);
    const float low_pass = share(14000.0f);
    const float bass_share = share(120.0f);
    const float bass = 0.5f * static_cast<float>(options.bass);
    const float room = 0.10f * static_cast<float>(options.room);
    // Lengths without a common factor, a little different for each ear.
    static constexpr std::size_t kLengths[2][4] = {{1423, 1777, 2143, 2539},
                                                   {1487, 1721, 2203, 2477}};
    for (std::size_t i = 0; i < stereo.size(); ++i) {
        Side& side = sides_[i % 2u];
        float sample = stereo[i];
        if (options.output != OutputStage::kClean) {
            side.high_pass += high_pass * (sample - side.high_pass);
            sample -= side.high_pass;
        }
        if (options.output == OutputStage::kNes) {
            side.low_pass += low_pass * (sample - side.low_pass);
            sample = side.low_pass;
        }
        if (options.bass > 0) {
            side.bass_low += bass_share * (sample - side.bass_low);
            side.bass_lower += bass_share * (side.bass_low - side.bass_lower);
            sample += bass * side.bass_lower;
        }
        if (options.room > 0) {
            float heard = 0.0f;
            for (std::size_t index = 0; index < 4u; ++index) {
                Echo& echo = echoes_[i % 2u][index];
                if (echo.line.empty()) {
                    echo.line.assign(kLengths[i % 2u][index], 0.0f);
                }
                const float back = echo.line[echo.at];
                echo.soft += 0.35f * (back - echo.soft);
                echo.line[echo.at] = sample + 0.72f * echo.soft;
                echo.at = (echo.at + 1u) % echo.line.size();
                heard += (index % 2u == 0u ? 1.0f : -1.0f) * back;
            }
            sample += room * heard;
        }
        stereo[i] = sample;
    }
    if (options.room == 0) {
        for (auto& ear : echoes_) {
            for (Echo& echo : ear) {
                echo = Echo{};
            }
        }
    }
}

} // namespace recca
