#ifndef RECCA_AUDIO_SOUND_STAGE_HPP
#define RECCA_AUDIO_SOUND_STAGE_HPP

#include <array>
#include <cstddef>
#include <vector>

namespace recca {

// What the finished sound passes on its way out of the console.
enum class OutputStage {
    kClean,   // straight from the chip, as with a Pro Sound mod
    kFamicom, // the amplifier's high-pass
    kNes,     // a stronger high-pass and a low-pass: less bass, softer
    kCount
};

struct StageOptions {
    OutputStage output = OutputStage::kClean;
    int bass = 0; // 0..kStageMax
    int room = 0;

    bool operator==(const StageOptions& other) const {
        return output == other.output && bass == other.bass && room == other.room;
    }
};
constexpr int kStageMax = 3;

// Works on everything that is heard, 48 kHz stereo.
class SoundStage {
public:
    void process(std::vector<float>& stereo, const StageOptions& options);

private:
    // One speaker's filters.
    struct Side {
        float high_pass = 0.0f;
        float low_pass = 0.0f;
        float bass_low = 0.0f;
        float bass_lower = 0.0f;
    };
    // An echo that gets duller each time around.
    struct Echo {
        std::vector<float> line;
        std::size_t at = 0;
        float soft = 0.0f;
    };
    std::array<Side, 2> sides_{};
    std::array<std::array<Echo, 4>, 2> echoes_;
};

} // namespace recca

#endif // RECCA_AUDIO_SOUND_STAGE_HPP
