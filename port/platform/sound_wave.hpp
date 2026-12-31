#ifndef RECCA_PLATFORM_SOUND_WAVE_HPP
#define RECCA_PLATFORM_SOUND_WAVE_HPP

#include <cstddef>
#include <cstdint>
#include <vector>

namespace recca::platform {

// The sound that can be heard right now, for a picture of it.  For one thread at a time.
class SoundWave {
public:
    static constexpr std::size_t kSamples = 4096;

    // The next stereo samples that go to the output.
    void add(const std::vector<float>& stereo);
    // behind: how many of the frames are not heard yet.
    void look(std::size_t behind);
    // Mono; the middle one is what is heard now, as far as there are any after it.
    const std::vector<float>& samples() const { return samples_; }

private:
    static constexpr std::size_t kRing = 16384;
    std::vector<float> ring_ = std::vector<float>(kRing, 0.0f);
    std::uint64_t written_ = 0;
    std::vector<float> samples_ = std::vector<float>(kSamples, 0.0f);
};

} // namespace recca::platform

#endif // RECCA_PLATFORM_SOUND_WAVE_HPP
