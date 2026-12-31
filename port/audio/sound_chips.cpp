#include "audio/sound_chips.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

// Written from the descriptions on nesdev.org.  The loudness of each chip follows the
// measurements listed there for the "mixe" chunk of NSFe files.

namespace recca {
namespace {

using u8 = std::uint8_t;
using u16 = std::uint16_t;

constexpr double kPulseLevel = 0.1494; // one console pulse channel at volume 15
constexpr unsigned kNoEvent = 1u << 16u; // nothing that can be heard happens before this

// A counter that starts over at period.  Returns how often it does within cycles.
unsigned run_counter(unsigned& counter, unsigned period, unsigned cycles) {
    if (cycles < counter) {
        counter -= cycles;
        return 0;
    }
    const unsigned after = cycles - counter;
    counter = period - after % period;
    return 1u + after / period;
}

// Konami VRC6: two pulse channels and a sawtooth.
class Vrc6 final : public SoundChip {
public:
    void write(u16 addr, u8 value) override {
        const unsigned channel = (addr >> 12u) - 9u;
        const unsigned part = addr & 0x0FFFu;
        if (addr < 0x9000u || channel > 2u || part > 3u) {
            return;
        }
        if (part == 3u) {
            if (channel == 0u) {
                halted_ = (value & 1u) != 0u;
                shift_ = (value & 4u) != 0u ? 8u : (value & 2u) != 0u ? 4u : 0u;
            }
            return;
        }
        Channel& target = channels_[channel];
        if (part == 0u) {
            target.control = value;
        } else if (part == 1u) {
            target.period = static_cast<u16>((target.period & 0x0F00u) | value);
        } else {
            target.period = static_cast<u16>((target.period & 0x00FFu) | ((value & 0x0Fu) << 8u));
            target.enabled = (value & 0x80u) != 0u;
            if (!target.enabled) {
                target.step = 0;
                saw_ = channel == 2u ? u8{0} : saw_;
            }
        }
    }

    unsigned cycles_to_next_event() const override {
        unsigned next = kNoEvent;
        for (std::size_t i = 0; i < channels_.size() && !halted_; ++i) {
            if (channels_[i].enabled && heard(i)) {
                next = std::min(next, channels_[i].counter);
            }
        }
        return next;
    }

    void advance(unsigned cycles) override {
        for (std::size_t i = 0; i < channels_.size() && !halted_; ++i) {
            Channel& channel = channels_[i];
            if (!channel.enabled) {
                continue;
            }
            const unsigned steps =
                run_counter(channel.counter, (channel.period >> shift_) + 1u, cycles);
            if (i < 2u) {
                channel.step = (channel.step + steps) % 16u;
                continue;
            }
            for (unsigned step = steps % 14u + (steps >= 14u ? 14u : 0u); step > 0u; --step) {
                channel.step = (channel.step + 1u) % 14u;
                if (channel.step == 0u) {
                    saw_ = 0;
                } else if (channel.step % 2u == 0u) {
                    saw_ = static_cast<u8>(saw_ + (channel.control & 0x3Fu));
                }
            }
        }
    }

    double level() const override {
        unsigned sum = channels_[2].enabled ? saw_ >> 3u : 0u;
        for (std::size_t i = 0; i < 2u; ++i) {
            const Channel& channel = channels_[i];
            const bool high = (channel.control & 0x80u) != 0u
                || 15u - channel.step <= ((channel.control >> 4u) & 7u);
            sum += channel.enabled && high ? channel.control & 0x0Fu : 0u;
        }
        return -kPulseLevel / 15.0 * sum; // upside down in the console's mix
    }

private:
    struct Channel {
        u8 control = 0;
        u16 period = 0;
        bool enabled = false;
        unsigned counter = 1;
        unsigned step = 0;
    };
    std::array<Channel, 3> channels_{};
    u8 saw_ = 0;
    bool halted_ = false;
    unsigned shift_ = 0;

    // Without volume, or with a level that never goes down, there is nothing to hear.
    bool heard(std::size_t channel) const {
        const u8 control = channels_[channel].control;
        return channel == 2u ? (control & 0x3Fu) != 0u || saw_ != 0u
                             : (control & 0x0Fu) != 0u && (control & 0x80u) == 0u;
    }
};

// Nintendo MMC5: two pulse channels like the console's, without sweep, and direct samples.
class Mmc5 final : public SoundChip {
public:
    void write(u16 addr, u8 value) override {
        if (addr == 0x5011u) {
            sample_ = value != 0u ? value : sample_;
        } else if (addr == 0x5015u) {
            for (unsigned i = 0; i < 2u; ++i) {
                pulses_[i].enabled = ((value >> i) & 1u) != 0u;
                pulses_[i].length = pulses_[i].enabled ? pulses_[i].length : 0u;
            }
        } else if (addr >= 0x5000u && addr < 0x5008u) {
            Pulse& pulse = pulses_[(addr >> 2u) & 1u];
            if ((addr & 3u) == 0u) {
                pulse.control = value;
            } else if ((addr & 3u) == 2u) {
                pulse.period = (pulse.period & 0x700u) | value;
            } else if ((addr & 3u) == 3u) {
                pulse.period = (pulse.period & 0x0FFu) | ((value & 7u) << 8u);
                pulse.length = pulse.enabled ? kLengths[value >> 3u] : 0u;
                pulse.step = 0;
                pulse.restart = true;
            }
        }
    }

    bool read(u16 addr, u8& value) override {
        if (addr != 0x5015u) {
            return false;
        }
        value = static_cast<u8>((pulses_[0].length > 0u ? 1u : 0u)
                                | (pulses_[1].length > 0u ? 2u : 0u));
        return true;
    }

    unsigned cycles_to_next_event() const override {
        unsigned next = clock_;
        for (const Pulse& pulse : pulses_) {
            if (volume(pulse) > 0u) {
                next = std::min(next, pulse.counter);
            }
        }
        return next;
    }

    void advance(unsigned cycles) override {
        for (Pulse& pulse : pulses_) {
            pulse.step = (pulse.step
                          + run_counter(pulse.counter, 2u * (pulse.period + 1u), cycles)) & 7u;
        }
        clock_ -= cycles;
        if (clock_ == 0u) {
            clock_ = kClock;
            for (Pulse& pulse : pulses_) {
                clock_pulse(pulse);
            }
        }
    }

    double level() const override {
        constexpr std::array<u8, 4> kHigh{0x02u, 0x06u, 0x1Eu, 0xF9u}; // by step
        unsigned sum = 0;
        for (const Pulse& pulse : pulses_) {
            const bool high = ((kHigh[pulse.control >> 6u] >> pulse.step) & 1u) != 0u;
            sum += high ? volume(pulse) : 0u;
        }
        return -(kPulseLevel / 15.0 * sum + 0.00335 * sample_);
    }

private:
    static constexpr unsigned kClock = 7457u; // 240 Hz
    static constexpr std::array<u8, 32> kLengths{
        10, 254, 20, 2, 40, 4, 80, 6, 160, 8, 60, 10, 14, 12, 26, 14,
        12, 16, 24, 18, 48, 20, 96, 22, 192, 24, 72, 26, 16, 28, 32, 30};
    struct Pulse {
        u8 control = 0;
        unsigned period = 0;
        unsigned counter = 2;
        unsigned step = 0;
        unsigned length = 0;
        unsigned decay = 0;
        unsigned divider = 0;
        bool enabled = false;
        bool restart = false;
    };
    std::array<Pulse, 2> pulses_{};
    unsigned clock_ = kClock;
    u8 sample_ = 0;

    static unsigned volume(const Pulse& pulse) {
        return pulse.length == 0u ? 0u
            : (pulse.control & 0x10u) != 0u ? pulse.control & 0x0Fu : pulse.decay;
    }

    static void clock_pulse(Pulse& pulse) {
        const bool loop = (pulse.control & 0x20u) != 0u;
        if (pulse.restart) {
            pulse.restart = false;
            pulse.decay = 15;
            pulse.divider = pulse.control & 0x0Fu;
        } else if (pulse.divider > 0u) {
            --pulse.divider;
        } else {
            pulse.divider = pulse.control & 0x0Fu;
            pulse.decay = pulse.decay > 0u ? pulse.decay - 1u : loop ? 15u : 0u;
        }
        if (!loop && pulse.length > 0u) {
            --pulse.length;
        }
    }
};

// Namco 163: up to eight channels that play waves of any shape from its 128 bytes.
class Namco163 final : public SoundChip {
public:
    void write(u16 addr, u8 value) override {
        if (addr >= 0xF800u) {
            address_ = value & 0x7Fu;
            steps_ = (value & 0x80u) != 0u;
        } else if (addr >= 0x4800u && addr < 0x5000u) {
            memory_[address_] = value;
            next_address();
        }
    }

    bool read(u16 addr, u8& value) override {
        if (addr < 0x4800u || addr >= 0x5000u) {
            return false;
        }
        value = memory_[address_];
        next_address();
        return true;
    }

    unsigned cycles_to_next_event() const override { return counter_; }

    void advance(unsigned cycles) override {
        counter_ -= cycles;
        if (counter_ > 0u) {
            return;
        }
        counter_ = 15;
        const unsigned count = channels();
        current_ = (current_ + 1u) % count;
        u8* const channel = &memory_[0x78u - 8u * current_];
        const unsigned frequency =
            channel[0] | (channel[2] << 8u) | ((channel[4] & 3u) << 16u);
        const unsigned length = 256u - (channel[4] & 0xFCu);
        unsigned phase = channel[1] | (channel[3] << 8u) | (channel[5] << 16u);
        phase = (phase + frequency) % (length << 16u);
        channel[1] = static_cast<u8>(phase);
        channel[3] = static_cast<u8>(phase >> 8u);
        channel[5] = static_cast<u8>(phase >> 16u);
        const unsigned at = ((phase >> 16u) + channel[6]) & 0xFFu;
        const int sample = (memory_[at / 2u] >> (at % 2u * 4u)) & 0x0F;
        outputs_[current_] = (sample - 8) * (channel[7] & 0x0F);
    }

    // The chip plays its channels in turn.  Their average has the same sound without
    // the whistle that eight channels cause.
    double level() const override {
        constexpr double kScale = kPulseLevel * 3.548 / 225.0; // 11 dB above a pulse
        const unsigned count = channels();
        int sum = 0;
        for (unsigned i = 0; i < count; ++i) {
            sum += outputs_[i];
        }
        return kScale * sum / count;
    }

private:
    std::array<u8, 128> memory_{};
    std::array<int, 8> outputs_{};
    unsigned address_ = 0;
    bool steps_ = false;
    unsigned counter_ = 15;
    unsigned current_ = 0;

    unsigned channels() const { return ((memory_[0x7F] >> 4u) & 7u) + 1u; }
    void next_address() { address_ = steps_ ? std::min(address_ + 1u, 0x7Fu) : address_; }
};

// Sunsoft 5B: three square channels with noise and one envelope, a relative of the AY-3-8910.
class Sunsoft5B final : public SoundChip {
public:
    Sunsoft5B() {
        for (std::size_t step = 2; step < amplitude_.size(); ++step) { // 1.5 dB each
            amplitude_[step] = kPulseLevel * 0.861
                * std::pow(10.0, (static_cast<double>(step) - 25.0) * 1.5 / 20.0);
        }
    }

    void write(u16 addr, u8 value) override {
        if (addr == 0xC000u) {
            selected_ = value;
        } else if (addr == 0xE000u && selected_ < 16u) {
            registers_[selected_] = value;
            if (selected_ == 13u) {
                envelope_step_ = 0;
                envelope_counter_ = envelope_period();
            }
        }
    }

    unsigned cycles_to_next_event() const override {
        unsigned next = kNoEvent;
        for (unsigned i = 0; i < 3u; ++i) {
            const bool envelope = (registers_[8u + i] & 0x10u) != 0u;
            if (!envelope && (registers_[8u + i] & 0x0Fu) == 0u) {
                continue;
            }
            if (((registers_[7] >> i) & 1u) == 0u) {
                next = std::min(next, tones_[i].counter);
            }
            if (((registers_[7] >> (i + 3u)) & 1u) == 0u) {
                next = std::min(next, noise_counter_);
            }
            if (envelope) {
                next = std::min(next, envelope_counter_);
            }
        }
        return next;
    }

    void advance(unsigned cycles) override {
        for (unsigned i = 0; i < 3u; ++i) {
            Tone& tone = tones_[i];
            const unsigned period = 16u * std::max(1u, registers_[2u * i]
                                                           | ((registers_[2u * i + 1u] & 0x0Fu) << 8u));
            tone.high = tone.high != (run_counter(tone.counter, period, cycles) % 2u == 1u);
        }
        for (unsigned steps = run_counter(noise_counter_, 32u * std::max(1u, registers_[6] & 0x1Fu), cycles);
             steps > 0u; --steps) {
            noise_ = (noise_ >> 1u) | (((noise_ ^ (noise_ >> 3u)) & 1u) << 16u);
        }
        for (unsigned steps = run_counter(envelope_counter_, envelope_period(), cycles); steps > 0u;
             --steps) {
            // After the first two ramps, the second one repeats every two ramps.
            envelope_step_ = envelope_step_ == 95u ? 32u : envelope_step_ + 1u;
        }
    }

    double level() const override {
        double sum = 0.0;
        for (unsigned i = 0; i < 3u; ++i) {
            const bool tone = tones_[i].high || ((registers_[7] >> i) & 1u) != 0u;
            const bool noise = (noise_ & 1u) != 0u || ((registers_[7] >> (i + 3u)) & 1u) != 0u;
            const unsigned volume = registers_[8u + i];
            if (tone && noise) {
                sum += amplitude_[(volume & 0x10u) != 0u ? envelope_level()
                                                        : (volume & 0x0Fu) * 2u + 1u];
            }
        }
        return sum;
    }

private:
    struct Tone {
        unsigned counter = 16;
        bool high = false;
    };
    std::array<double, 32> amplitude_{};
    std::array<u8, 16> registers_{0, 0, 0, 0, 0, 0, 0, 0xFF};
    unsigned selected_ = 0;
    std::array<Tone, 3> tones_{};
    unsigned noise_ = 1;
    unsigned noise_counter_ = 32;
    unsigned envelope_counter_ = 16;
    unsigned envelope_step_ = 0; // 32 for each ramp

    unsigned envelope_period() const {
        return 16u * std::max(1u, static_cast<unsigned>(registers_[11] | (registers_[12] << 8u)));
    }

    unsigned envelope_level() const {
        const unsigned shape = registers_[13] & 0x0Fu;
        const bool goes_on = (shape & 8u) != 0u;
        const bool attack = (shape & 4u) != 0u;
        const bool alternate = (shape & 2u) != 0u;
        const bool hold = (shape & 1u) != 0u;
        const unsigned ramp = envelope_step_ / 32u;
        const unsigned at = envelope_step_ % 32u;
        if (ramp > 0u && !goes_on) {
            return 0;
        }
        if (ramp > 0u && hold) {
            return attack != alternate ? 31u : 0u;
        }
        const bool up = attack != (alternate && ramp % 2u == 1u);
        return up ? at : 31u - at;
    }
};

// Famicom Disk System: one channel with a wave of 64 steps, bent by a second table.
class DiskSystem final : public SoundChip {
public:
    void write(u16 addr, u8 value) override {
        if (addr >= 0x4040u && addr < 0x4080u) {
            if (wave_locked_) {
                wave_[addr - 0x4040u] = value & 0x3Fu;
            }
            return;
        }
        switch (addr) {
        case 0x4080u: volume_.write(value, speed_); break;
        case 0x4082u: pitch_ = (pitch_ & 0xF00u) | value; break;
        case 0x4083u:
            pitch_ = (pitch_ & 0x0FFu) | ((value & 0x0Fu) << 8u);
            envelopes_off_ = (value & 0x40u) != 0u;
            wave_halted_ = (value & 0x80u) != 0u;
            if (wave_halted_) {
                wave_phase_ = 0;
            }
            break;
        case 0x4084u: bend_.write(value, speed_); break;
        case 0x4085u: set_counter(value); break;
        case 0x4086u: bend_pitch_ = (bend_pitch_ & 0xF00u) | value; break;
        case 0x4087u:
            bend_pitch_ = (bend_pitch_ & 0x0FFu) | ((value & 0x0Fu) << 8u);
            bend_halted_ = (value & 0x80u) != 0u;
            if (bend_halted_) {
                bend_phase_ = 0;
            }
            break;
        case 0x4088u:
            if (bend_halted_) {
                bend_table_[bend_step_ / 2u] = value & 7u;
                bend_step_ = (bend_step_ + 2u) & 63u;
            }
            break;
        case 0x4089u:
            wave_locked_ = (value & 0x80u) != 0u;
            master_ = value & 3u;
            break;
        case 0x408Au: speed_ = value; break;
        default: break;
        }
    }

    bool read(u16 addr, u8& value) override {
        if (addr >= 0x4040u && addr < 0x4080u) {
            value = static_cast<u8>(0x40u | wave_[addr - 0x4040u]);
        } else if (addr == 0x4090u) {
            value = static_cast<u8>(0x40u | volume_.gain);
        } else if (addr == 0x4092u) {
            value = static_cast<u8>(0x40u | bend_.gain);
        } else {
            return false;
        }
        return true;
    }

    unsigned cycles_to_next_event() const override { return counter_; }

    void advance(unsigned cycles) override {
        if (!envelopes_off_ && !wave_halted_ && speed_ != 0u) {
            volume_.advance(cycles, speed_);
            bend_.advance(cycles, speed_);
        }
        counter_ -= cycles;
        if (counter_ > 0u) {
            return;
        }
        counter_ = 16;
        if (!bend_halted_) {
            bend_phase_ += bend_pitch_;
            if (bend_phase_ >= 0x1000u) {
                bend_phase_ -= 0x1000u;
                step_bend();
            }
        }
        if (!wave_halted_) {
            const unsigned before = wave_phase_ >> 18u;
            wave_phase_ = (wave_phase_ + bent_pitch()) & 0xFFFFFFu;
            if (wave_phase_ >> 18u < before) {
                gain_ = std::min(volume_.gain, 32u); // changes only between two waves
            }
        } else {
            gain_ = std::min(volume_.gain, 32u);
        }
        if (!wave_locked_) {
            constexpr std::array<double, 4> kMaster{1.0, 2.0 / 3.0, 0.5, 0.4};
            constexpr double kScale = 2.4 * kPulseLevel / (32.0 * 63.0);
            output_ = kScale * kMaster[master_] * gain_ * wave_[wave_phase_ >> 18u];
        }
        constexpr double kSoften = 0.106; // low-pass at 2 kHz
        level_ += kSoften * (output_ - level_);
    }

    double level() const override { return level_; }

private:
    struct Envelope {
        u8 control = 0x80u;
        unsigned gain = 0;
        unsigned counter = 0;

        unsigned period(unsigned speed) const {
            return 8u * ((control & 0x3Fu) + 1u) * (speed + 1u);
        }
        void write(u8 value, unsigned speed) {
            control = value;
            counter = period(speed);
            if ((value & 0x80u) != 0u) {
                gain = value & 0x3Fu;
            }
        }
        void advance(unsigned cycles, unsigned speed) {
            if ((control & 0x80u) != 0u) {
                return;
            }
            if (counter > cycles) {
                counter -= cycles;
                return;
            }
            counter = period(speed);
            if ((control & 0x40u) != 0u) {
                gain += gain < 32u ? 1u : 0u;
            } else {
                gain -= gain > 0u ? 1u : 0u;
            }
        }
    };

    std::array<u8, 64> wave_{};
    std::array<u8, 32> bend_table_{};
    Envelope volume_;
    Envelope bend_;
    unsigned speed_ = 0xE8u; // what the BIOS writes
    unsigned pitch_ = 0;
    unsigned bend_pitch_ = 0;
    unsigned wave_phase_ = 0;
    unsigned bend_phase_ = 0;
    unsigned bend_step_ = 0;
    int bend_counter_ = 0; // -64..63
    unsigned gain_ = 0;
    unsigned master_ = 0;
    unsigned counter_ = 16;
    bool envelopes_off_ = false;
    bool wave_halted_ = true;
    bool bend_halted_ = true;
    bool wave_locked_ = false;
    double output_ = 0.0;
    double level_ = 0.0;

    void set_counter(int value) {
        value &= 0x7F;
        bend_counter_ = value >= 64 ? value - 128 : value;
    }

    void step_bend() {
        constexpr std::array<int, 8> kChange{0, 1, 2, 4, 0, -4, -2, -1};
        const unsigned entry = bend_table_[bend_step_ / 2u];
        set_counter(entry == 4u ? 0 : bend_counter_ + kChange[entry]);
        bend_step_ = (bend_step_ + 1u) & 63u;
    }

    // The chip's own odd rounding.
    unsigned bent_pitch() const {
        int bend = bend_counter_ * static_cast<int>(bend_.gain);
        if ((bend & 0x0F) != 0 && (bend & 0x800) == 0) {
            bend += 0x20;
        }
        bend = ((bend + 0x400) >> 4) & 0xFF;
        return (pitch_ * static_cast<unsigned>(bend)) & 0xFFFFFu;
    }
};

// Konami VRC7: six channels of FM, a smaller YM2413 (OPLL) with instruments of its own.  In
// each channel one sine wave, the modulator, bends the phase of another one, the carrier.
class Vrc7 final : public SoundChip {
public:
    Vrc7() {
        for (std::size_t i = 0; i < 256u; ++i) {
            constexpr double kPi = 3.14159265358979323846;
            const double at = std::sin((static_cast<double>(i) + 0.5) * kPi / 512.0);
            sine_[i] = static_cast<u16>(std::lround(-std::log2(at) * 256.0));
            power_[i] = static_cast<u16>(
                std::lround(std::pow(2.0, 1.0 - static_cast<double>(i + 1u) / 256.0) * 1024.0));
        }
    }

    void write(u16 addr, u8 value) override {
        if (addr == 0x9010u) {
            selected_ = value;
        } else if (addr == 0x9030u) {
            set_register(selected_, value);
        }
    }

    unsigned cycles_to_next_event() const override { return counter_; }

    void advance(unsigned cycles) override {
        counter_ -= cycles;
        if (counter_ > 0u) {
            return;
        }
        counter_ = 36; // 49716 Hz
        ++clock_;
        int sum = 0;
        for (Channel& channel : channels_) {
            sum += next_output(channel);
        }
        constexpr double kScale = kPulseLevel * 3.548 / 2.0 / 4096.0; // 11 dB above a pulse
        level_ = kScale * sum;
    }

    double level() const override { return level_; }

private:
    enum class Stage { kDamp, kAttack, kDecay, kSustain, kRelease };
    static constexpr unsigned kSilent = 127; // steps of 0.375 dB
    struct Wave {
        unsigned phase = 0; // 19 bits
        unsigned fall = kSilent;
        Stage stage = Stage::kRelease;
    };
    struct Channel {
        std::array<Wave, 2> waves{}; // the modulator, then the carrier
        unsigned pitch = 0;          // 9 bits
        unsigned octave = 0;
        bool key = false;
        bool sustain = false;
        unsigned instrument = 0;
        unsigned volume = 0;
        std::array<int, 2> last{}; // of the modulator, for its feedback
    };
    using Patch = std::array<u8, 8>;

    std::array<Patch, 16> patches_{{
        {0, 0, 0, 0, 0, 0, 0, 0}, // the one that a tune can set
        {0x03, 0x21, 0x05, 0x06, 0xE8, 0x81, 0x42, 0x27},
        {0x13, 0x41, 0x14, 0x0D, 0xD8, 0xF6, 0x23, 0x12},
        {0x11, 0x11, 0x08, 0x08, 0xFA, 0xB2, 0x20, 0x12},
        {0x31, 0x61, 0x0C, 0x07, 0xA8, 0x64, 0x61, 0x27},
        {0x32, 0x21, 0x1E, 0x06, 0xE1, 0x76, 0x01, 0x28},
        {0x02, 0x01, 0x06, 0x00, 0xA3, 0xE2, 0xF4, 0xF4},
        {0x21, 0x61, 0x1D, 0x07, 0x82, 0x81, 0x11, 0x07},
        {0x23, 0x21, 0x22, 0x17, 0xA2, 0x72, 0x01, 0x17},
        {0x35, 0x11, 0x25, 0x00, 0x40, 0x73, 0x72, 0x01},
        {0xB5, 0x01, 0x0F, 0x0F, 0xA8, 0xA5, 0x51, 0x02},
        {0x17, 0xC1, 0x24, 0x07, 0xF8, 0xF8, 0x22, 0x12},
        {0x71, 0x23, 0x11, 0x06, 0x65, 0x74, 0x18, 0x16},
        {0x01, 0x02, 0xD3, 0x05, 0xC9, 0x95, 0x03, 0x02},
        {0x61, 0x63, 0x0C, 0x00, 0x94, 0xC0, 0x33, 0xF6},
        {0x21, 0x72, 0x0D, 0x00, 0xC1, 0xD5, 0x56, 0x06},
    }};
    std::array<u16, 256> sine_{};  // a quarter of the wave, as a logarithm: 256 for 6 dB
    std::array<u16, 256> power_{}; // back from the logarithm
    std::array<Channel, 6> channels_{};
    unsigned selected_ = 0;
    unsigned counter_ = 36;
    unsigned clock_ = 0;
    double level_ = 0.0;

    void set_register(unsigned number, u8 value) {
        if (number < 8u) {
            patches_[0][number] = value;
            return;
        }
        const unsigned index = number & 0x0Fu;
        if (index >= channels_.size()) {
            return;
        }
        Channel& channel = channels_[index];
        switch (number >> 4u) {
        case 1u:
            channel.pitch = (channel.pitch & 0x100u) | value;
            break;
        case 2u: {
            channel.pitch = (channel.pitch & 0x0FFu) | ((value & 1u) << 8u);
            channel.octave = (value >> 1u) & 7u;
            channel.sustain = (value & 0x20u) != 0u;
            const bool key = (value & 0x10u) != 0u;
            if (key && !channel.key) {
                channel.waves[0].stage = channel.waves[1].stage = Stage::kDamp;
            } else if (!key && channel.key) {
                channel.waves[1].stage = Stage::kRelease; // the modulator goes on
            }
            channel.key = key;
            break;
        }
        case 3u:
            channel.instrument = value >> 4u;
            channel.volume = value & 0x0Fu;
            break;
        default:
            break;
        }
    }

    // How far the loudness moves in this sample.  rate: 0..63
    unsigned envelope_step(unsigned rate) const {
        static constexpr std::array<std::array<u8, 8>, 4> kPattern{{{0, 1, 0, 1, 0, 1, 0, 1},
                                                                  {0, 1, 0, 1, 1, 1, 0, 1},
                                                                  {0, 1, 1, 1, 0, 1, 1, 1},
                                                                  {0, 1, 1, 1, 1, 1, 1, 1}}};
        const unsigned speed = rate / 4u;
        const std::array<u8, 8>& pattern = kPattern[rate % 4u];
        if (speed == 0u) {
            return 0;
        }
        if (speed >= 14u) {
            return speed == 14u ? 1u + (rate % 4u > 0u ? pattern[clock_ % 8u] : 0u) : 2u;
        }
        const unsigned shift = 13u - speed;
        return (clock_ & ((1u << shift) - 1u)) != 0u ? 0u : pattern[(clock_ >> shift) % 8u];
    }

    void move_envelope(const Channel& channel, const Patch& patch, unsigned which, Wave& wave) const {
        const bool holds = (patch[which] & 0x20u) != 0u;
        const unsigned pitch = (channel.octave << 1u) | (channel.pitch >> 8u);
        const unsigned faster = (patch[which] & 0x10u) != 0u ? pitch : pitch >> 2u;
        const u8 start = patch[4u + which];
        const u8 end = patch[6u + which];
        const unsigned rate = wave.stage == Stage::kDamp ? 12u
            : wave.stage == Stage::kAttack ? start >> 4u
            : wave.stage == Stage::kDecay ? start & 0x0Fu
            : wave.stage == Stage::kSustain ? (holds ? 0u : end & 0x0Fu)
            : channel.sustain ? 5u : holds ? end & 0x0Fu : 7u;
        const unsigned step = rate == 0u ? 0u : envelope_step(std::min(4u * rate + faster, 63u));
        if (wave.stage == Stage::kAttack) {
            if (start >= 0xF0u) {
                wave.fall = 0;
            } else if (step > 0u) { // fast at first, then slower
                wave.fall -= std::min(wave.fall, (wave.fall * 5u * step >> 4u) + 1u);
            }
            wave.stage = wave.fall == 0u ? Stage::kDecay : wave.stage;
            return;
        }
        wave.fall = std::min(wave.fall + step, kSilent);
        if (wave.stage == Stage::kDecay && wave.fall >= (end >> 4u) * 8u) { // 3 dB each
            wave.stage = Stage::kSustain;
        } else if (wave.stage == Stage::kDamp && wave.fall == kSilent) {
            wave.stage = Stage::kAttack;
            wave.phase = 0;
        }
    }

    void move_phase(const Channel& channel, u8 control, Wave& wave) const {
        static constexpr std::array<u8, 16> kTwice{1, 2, 4, 6, 8, 10, 12, 14,
                                                   16, 18, 20, 20, 24, 24, 30, 30};
        int pitch = static_cast<int>(2u * channel.pitch);
        if ((control & 0x40u) != 0u) { // vibrato, 6 Hz
            const int most = static_cast<int>(channel.pitch >> 6u);
            const unsigned at = (clock_ >> 10u) & 7u;
            const int change = at % 4u == 0u ? 0 : at % 2u != 0u ? most / 2 : most;
            pitch += at < 4u ? change : -change;
        }
        wave.phase = (wave.phase
                      + ((static_cast<unsigned>(pitch) * kTwice[control & 0x0Fu] << channel.octave) >> 2u))
            & 0x7FFFFu;
    }

    // Less for higher notes, in steps of 0.375 dB
    static unsigned key_scaling(const Channel& channel, unsigned amount) {
        static constexpr std::array<u8, 16> kHighest{0, 48, 64, 74, 80, 86, 90, 94,
                                                     96, 100, 102, 104, 106, 108, 110, 112};
        const unsigned lower = 16u * (7u - channel.octave);
        const unsigned highest = kHighest[channel.pitch >> 5u];
        return amount == 0u || highest <= lower ? 0u : (highest - lower) >> (3u - amount);
    }

    int wave_output(const Wave& wave, int bend, unsigned softer, bool half) const {
        const unsigned at = (wave.phase >> 9u) + static_cast<unsigned>(bend);
        const bool negative = (at & 0x200u) != 0u;
        const unsigned fall = std::min(wave.fall + softer, 4u * kSilent);
        if ((negative && half) || wave.fall >= kSilent - 3u) {
            return 0;
        }
        const unsigned quarter = (at & 0x100u) != 0u ? 255u - (at & 0xFFu) : at & 0xFFu;
        const unsigned total = sine_[quarter] + 16u * fall;
        const int size = static_cast<int>((2u * power_[total & 0xFFu]) >> std::min(total >> 8u, 15u));
        return negative ? -size : size;
    }

    int next_output(Channel& channel) {
        const Patch& patch = patches_[channel.instrument];
        for (unsigned which = 0; which < 2u; ++which) {
            Wave& wave = channel.waves[which];
            move_envelope(channel, patch, which, wave);
            move_phase(channel, patch[which], wave);
        }
        if (channel.waves[1].fall >= kSilent) {
            channel.last = {};
            return 0;
        }
        const unsigned at = (clock_ >> 6u) % 210u; // tremolo, 3.7 Hz
        const unsigned tremolo = (at < 105u ? at : 209u - at) / 8u;
        const auto softer = [&](unsigned which, unsigned amount) {
            return amount + key_scaling(channel, patch[2u + which] >> 6u)
                + ((patch[which] & 0x80u) != 0u ? tremolo : 0u);
        };
        const unsigned feedback = patch[3] & 7u;
        const int own = feedback == 0u ? 0
            : (channel.last[0] + channel.last[1]) / (1 << (9u - feedback));
        const int modulator = wave_output(channel.waves[0], own, softer(0u, 2u * (patch[2] & 0x3Fu)),
                                          (patch[3] & 0x08u) != 0u);
        channel.last = {channel.last[1], modulator};
        return wave_output(channel.waves[1], modulator, softer(1u, 8u * channel.volume),
                           (patch[3] & 0x10u) != 0u);
    }
};

} // namespace

bool SoundChip::read(u16, u8&) {
    return false;
}

std::vector<std::unique_ptr<SoundChip>> make_sound_chips(unsigned bits) {
    std::vector<std::unique_ptr<SoundChip>> chips;
    if ((bits & kChipVrc6) != 0u) {
        chips.push_back(std::make_unique<Vrc6>());
    }
    if ((bits & kChipVrc7) != 0u) {
        chips.push_back(std::make_unique<Vrc7>());
    }
    if ((bits & kChipDiskSystem) != 0u) {
        chips.push_back(std::make_unique<DiskSystem>());
    }
    if ((bits & kChipMmc5) != 0u) {
        chips.push_back(std::make_unique<Mmc5>());
    }
    if ((bits & kChipNamco163) != 0u) {
        chips.push_back(std::make_unique<Namco163>());
    }
    if ((bits & kChipSunsoft5B) != 0u) {
        chips.push_back(std::make_unique<Sunsoft5B>());
    }
    return chips;
}

} // namespace recca
