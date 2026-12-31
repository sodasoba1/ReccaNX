#include "platform/sound_wave.hpp"

#include <algorithm>

namespace recca::platform {

void SoundWave::add(const std::vector<float>& stereo) {
    for (std::size_t i = 0; i + 1u < stereo.size(); i += 2u) {
        ring_[static_cast<std::size_t>(written_++ % kRing)] = 0.5f * (stereo[i] + stereo[i + 1u]);
    }
}

void SoundWave::look(std::size_t behind) {
    const std::uint64_t later = std::min<std::uint64_t>(behind, kRing - kSamples);
    const std::uint64_t heard = written_ > later ? written_ - later : 0u;
    const std::uint64_t end = std::min(written_, heard + kSamples / 2u);
    for (std::size_t i = 0; i < kSamples; ++i) {
        const std::uint64_t back = kSamples - i;
        samples_[i] = end >= back ? ring_[static_cast<std::size_t>((end - back) % kRing)] : 0.0f;
    }
}

} // namespace recca::platform
