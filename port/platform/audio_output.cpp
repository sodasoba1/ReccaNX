#include "platform/audio_output.hpp"

#include "audio/apu.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace recca::platform {
namespace {

constexpr std::size_t kChannels = 2u;
constexpr std::size_t kTargetFrames = 3072u; // 64 ms
constexpr std::size_t kMaxFrames = kTargetFrames * 3u;
constexpr std::size_t kRingFrames = 32768u;   // room for what stop() leaves behind, too
constexpr std::size_t kDeviceFrames = 1024u;
constexpr double kMaxRateChange = 0.005;      // under a tenth of a semitone
constexpr int kFullVolume = 10;
constexpr std::size_t kFadeFrames = 384u;     // 8 ms

std::int16_t scaled(std::int16_t sample, std::size_t part, std::size_t whole) {
    return static_cast<std::int16_t>(static_cast<std::int32_t>(sample)
                                     * static_cast<std::int32_t>(part)
                                     / static_cast<std::int32_t>(whole));
}

} // namespace

AudioOutput::AudioOutput() : ring_(kRingFrames * kChannels) {}

AudioOutput::~AudioOutput() {
    if (device_ != 0) {
        SDL_CloseAudioDevice(device_);
    }
}

bool AudioOutput::open(Logger& log, std::function<void()> on_thread_start) {
    on_thread_start_ = std::move(on_thread_start);
    SDL_AudioSpec want{};
    want.freq = static_cast<int>(Apu::kSampleRate);
    want.format = AUDIO_S16SYS;
    want.channels = static_cast<Uint8>(kChannels);
    want.samples = static_cast<Uint16>(kDeviceFrames);
    want.callback = callback;
    want.userdata = this;
    // No allowed changes: SDL converts when the hardware format differs.
    device_ = SDL_OpenAudioDevice(nullptr, 0, &want, nullptr, 0);
    if (device_ == 0) {
        log.error("audio device unavailable: %s", SDL_GetError());
        return false;
    }
    SDL_PauseAudioDevice(device_, 0);
    return true;
}

// --- The writer's side -----------------------------------------------------

void AudioOutput::stop() {
    // Cutting the sound off, or pausing the device, would click: fill() fades it out.
    stop_at_ = written_.load();
    rate_scale_ = 1.0;
    level_ = 0.0;
    started_ = false;
    gain_ = 0.0f;
}

std::size_t AudioOutput::waiting() const {
    const std::uint64_t written = written_.load();
    return static_cast<std::size_t>(written - std::min(read_.load(), written)) + kDeviceFrames;
}

void AudioOutput::push(const std::vector<float>& stereo, int volume) {
    const std::size_t frames = stereo.size() / kChannels;
    if (device_ == 0 || frames == 0u) {
        return;
    }
    const std::uint64_t written = written_.load();
    const std::uint64_t read = read_.load();
    const std::size_t queued =
        static_cast<std::size_t>(written - std::min(std::max(read, stop_at_.load()), written));
    if (queued > kMaxFrames || written - read + kTargetFrames + frames > kRingFrames) {
        return; // running faster than real time
    }
    const unsigned long gaps = gaps_.load();
    std::size_t silence = 0;
    if (!started_ || gaps != seen_gaps_) { // start, or it ran dry
        silence = kTargetFrames - std::min(frames + queued, kTargetFrames);
        gain_ = 0.0f;
        level_ = 0.0;
        seen_gaps_ = gaps;
        started_ = true;
    }
    // fill() sees none of this before written_ moves on.
    std::uint64_t at = written;
    const auto add_frame = [&](std::int16_t left, std::int16_t right) {
        const std::size_t slot = static_cast<std::size_t>(at % kRingFrames) * kChannels;
        ring_[slot] = left;
        ring_[slot + 1u] = right;
        ++at;
    };
    for (std::size_t frame = 0; frame < silence; ++frame) {
        add_frame(0, 0);
    }
    // Changes of the volume are gradual, too.
    const float gain = 32767.0f * static_cast<float>(volume) / static_cast<float>(kFullVolume);
    const float step = 32767.0f / static_cast<float>(kFadeFrames);
    const auto sample = [this](float value) {
        return static_cast<std::int16_t>(
            std::lround(std::clamp(value * gain_, -32768.0f, 32767.0f)));
    };
    for (std::size_t frame = 0; frame < frames; ++frame) {
        gain_ += std::clamp(gain - gain_, -step, step);
        add_frame(sample(stereo[frame * kChannels]), sample(stereo[frame * kChannels + 1u]));
    }
    written_.store(at, std::memory_order_release);

    // The device takes sound in blocks, so follow the average and not each step: the
    // pitch would waver.
    const double target = static_cast<double>(kTargetFrames);
    const double level = static_cast<double>(queued + silence + frames) - target;
    level_ += 0.05 * (level - level_);
    rate_scale_ = 1.0 - kMaxRateChange * std::clamp(level_ / target, -1.0, 1.0);
}

// --- The device's side -----------------------------------------------------

void SDLCALL AudioOutput::callback(void* self, Uint8* stream, int size) {
    static_cast<AudioOutput*>(self)->fill(
        reinterpret_cast<std::int16_t*>(stream),
        static_cast<std::size_t>(size) / (sizeof(std::int16_t) * kChannels));
}

// Copy frames from the ring.  The last ones before a silence fade out.
void AudioOutput::play(std::int16_t* out, std::size_t frames, bool last) {
    const std::uint64_t read = read_.load(std::memory_order_relaxed);
    const std::size_t fade_out = last ? std::min(frames, kFadeFrames) : 0u;
    for (std::size_t frame = 0; frame < frames; ++frame) {
        const std::size_t slot =
            static_cast<std::size_t>((read + frame) % kRingFrames) * kChannels;
        const std::size_t left = frames - frame;
        for (std::size_t channel = 0; channel < kChannels; ++channel) {
            std::int16_t value = ring_[slot + channel];
            if (fade_in_ > 0u) {
                value = scaled(value, kFadeFrames - fade_in_, kFadeFrames);
            }
            if (left <= fade_out) {
                value = scaled(value, left - 1u, fade_out);
            }
            out[frame * kChannels + channel] = value;
        }
        fade_in_ -= fade_in_ > 0u ? 1u : 0u;
    }
    read_.store(read + frames, std::memory_order_release);
}

void AudioOutput::fill(std::int16_t* out, std::size_t frames) {
    if (!thread_started_) {
        thread_started_ = true;
        if (on_thread_start_) {
            on_thread_start_();
        }
    }
    const Uint64 now = SDL_GetPerformanceCounter();
    const double seconds = static_cast<double>(now - last_call_)
        / static_cast<double>(SDL_GetPerformanceFrequency());
    if (playing_ && seconds > 1.5 * static_cast<double>(frames) / Apu::kSampleRate) {
        ++late_;
    }
    last_call_ = now;

    std::fill(out, out + frames * kChannels, std::int16_t{0});
    std::size_t done = 0;
    const std::uint64_t stop_at = stop_at_.load();
    if (read_.load() < stop_at) {
        const std::size_t left = static_cast<std::size_t>(stop_at - read_.load());
        if (playing_) {
            done = std::min({left, frames, kFadeFrames});
            play(out, done, true);
        }
        read_ = stop_at;
        playing_ = false;
    }
    const std::uint64_t written = written_.load(std::memory_order_acquire);
    const std::size_t queued = static_cast<std::size_t>(written - read_.load());
    if (queued == 0u && !playing_) {
        return;
    }
    if (!playing_) {
        playing_ = true;
        fade_in_ = kFadeFrames;
    }
    const std::size_t wanted = frames - done;
    if (queued < wanted) {
        play(out + done * kChannels, queued, true);
        playing_ = false;
        gaps_ += written == stop_at ? 0u : 1u; // after stop() it has to end
        return;
    }
    play(out + done * kChannels, wanted, false);
}

} // namespace recca::platform
