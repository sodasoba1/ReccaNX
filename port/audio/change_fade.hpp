#ifndef RECCA_AUDIO_CHANGE_FADE_HPP
#define RECCA_AUDIO_CHANGE_FADE_HPP

#include <array>
#include <cstddef>
#include <vector>

namespace recca {

// Makes the jump from one sound to another a short fade, so that it does not click.
class ChangeFade {
public:
    // The next samples come from something else.
    void begin() { tail_ = last_; }
    // Stereo.  Call for all samples in turn.
    void apply(std::vector<float>& samples) {
        constexpr float kFall = 0.995f; // for each sample; gone after a hundredth of a second
        for (std::size_t i = 0; i < samples.size(); ++i) {
            samples[i] += tail_[i % 2u];
            tail_[i % 2u] *= kFall;
        }
        if (samples.size() >= 2u) {
            last_ = {samples[samples.size() - 2u], samples[samples.size() - 1u]};
        }
    }

private:
    std::array<float, 2> last_{};
    std::array<float, 2> tail_{};
};

} // namespace recca

#endif // RECCA_AUDIO_CHANGE_FADE_HPP
