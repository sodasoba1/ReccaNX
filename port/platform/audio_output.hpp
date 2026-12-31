#ifndef RECCA_PLATFORM_AUDIO_OUTPUT_HPP
#define RECCA_PLATFORM_AUDIO_OUTPUT_HPP

#include "platform/logger.hpp"

#include <SDL.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

namespace recca::platform {

// Sound output through a queue that is kept at a steady length.  One thread at a time
// fills it with push() and stop(); SDL's own thread empties it in fill().
class AudioOutput {
public:
    AudioOutput();
    ~AudioOutput();
    AudioOutput(const AudioOutput&) = delete;
    AudioOutput& operator=(const AudioOutput&) = delete;

    // SDL_INIT_AUDIO must be active.  on_thread_start runs once on SDL's thread, for
    // example to choose a core and a priority.
    bool open(Logger& log, std::function<void()> on_thread_start);
    bool is_open() const { return device_ != 0; }

    // Fade out what is queued and go silent until the next push().
    void stop();
    // Queue pairs of left and right.  volume is 0..10.
    void push(const std::vector<float>& stereo, int volume);

    // Factor for Apu::set_rate_scale(): slightly above 1 when the queue runs
    // low and below 1 when it fills up, because the game's 60.0988 Hz, the
    // display and the audio clock never agree exactly.
    double rate_scale() const { return rate_scale_; }

    // Frames that were pushed and are not heard yet.
    std::size_t waiting() const;

    // How often the queue ran dry while playing.  Each time is a short silence.
    unsigned long gaps() const { return gaps_; }
    // How often the device asked for sound so late that it may have run out itself.
    unsigned long late() const { return late_; }

private:
    SDL_AudioDeviceID device_ = 0;
    std::function<void()> on_thread_start_;

    // A ring of stereo frames.  Both counters only go up; the writer owns the first one.
    std::vector<std::int16_t> ring_;
    std::atomic<std::uint64_t> written_{0};
    std::atomic<std::uint64_t> read_{0};
    std::atomic<std::uint64_t> stop_at_{0}; // everything before this frame is to be dropped
    std::atomic<unsigned long> gaps_{0};
    std::atomic<unsigned long> late_{0};

    // The writer's
    double rate_scale_ = 1.0;
    bool started_ = false;
    unsigned long seen_gaps_ = 0;
    float gain_ = 0.0f;  // of the last sample
    double level_ = 0.0; // of the queue, averaged

    // The reader's
    bool thread_started_ = false;
    bool playing_ = false;
    std::size_t fade_in_ = 0; // frames of it that are left
    Uint64 last_call_ = 0;

    void fill(std::int16_t* out, std::size_t frames);
    void play(std::int16_t* out, std::size_t frames, bool last);
    static void SDLCALL callback(void* self, Uint8* stream, int size);
};

} // namespace recca::platform

#endif // RECCA_PLATFORM_AUDIO_OUTPUT_HPP
