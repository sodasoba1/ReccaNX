#ifndef RECCA_AUDIO_RESAMPLED_STREAM_HPP
#define RECCA_AUDIO_RESAMPLED_STREAM_HPP

#include "audio/music_stream.hpp"

#include <algorithm>
#include <array>
#include <cstddef>

namespace recca {

struct StereoSample {
    float left = 0.0f;
    float right = 0.0f;
};

// Smooth curve through b and c; t runs from 0 at b to 1 at c.
inline float interpolate(float a, float b, float c, float d, float t) {
    const float slope_b = 0.5f * (c - a);
    const float slope_c = 0.5f * (d - b);
    const float cube = 2.0f * (b - c) + slope_b + slope_c;
    const float square = 3.0f * (c - b) - 2.0f * slope_b - slope_c;
    return ((cube * t + square) * t + slope_b) * t + b;
}

// A recording at any rate, turned into 48 kHz.
class ResampledStream : public MusicStream {
public:
    bool render(float* samples, std::size_t frames) override {
        for (std::size_t frame = 0; frame < frames; ++frame) {
            while (position_ >= 1.0 && !over_) {
                std::copy(window_.begin() + 1, window_.end(), window_.begin());
                over_ = !next_sample(window_[3]);
                position_ -= 1.0;
            }
            const auto& w = window_;
            const float t = static_cast<float>(position_);
            samples[2u * frame] = over_ ? 0.0f
                : kLevel * interpolate(w[0].left, w[1].left, w[2].left, w[3].left, t);
            samples[2u * frame + 1u] = over_ ? 0.0f
                : kLevel * interpolate(w[0].right, w[1].right, w[2].right, w[3].right, t);
            position_ += rate_ / kOutputRate;
        }
        return !over_;
    }

protected:
    static constexpr double kOutputRate = 48000.0;
    static constexpr float kLevel = 0.35f; // songs are mastered much louder than the game

    double rate_ = kOutputRate; // of the recording

    // False at the end.
    virtual bool next_sample(StereoSample& sample) = 0;

private:
    // The output lies between window_[1] and window_[2].
    std::array<StereoSample, 4> window_{};
    double position_ = 1.0;
    bool over_ = false;
};

} // namespace recca

#endif // RECCA_AUDIO_RESAMPLED_STREAM_HPP
