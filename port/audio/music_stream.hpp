#ifndef RECCA_AUDIO_MUSIC_STREAM_HPP
#define RECCA_AUDIO_MUSIC_STREAM_HPP

#include "audio/apu.hpp"

#include <cstddef>

namespace recca {

// Music that can take the place of a track of the game.
class MusicStream {
public:
    virtual ~MusicStream() = default;

    // Fill samples with the next frames of 48 kHz stereo (left, right, left ...).
    // Returns false once the music is over; the rest is silence then.
    virtual bool render(float* samples, std::size_t frames) = 0;
    // Only for music from the console's sound chip.
    virtual void set_channel_options(const ChannelOptions&) {}
};

} // namespace recca

#endif // RECCA_AUDIO_MUSIC_STREAM_HPP
