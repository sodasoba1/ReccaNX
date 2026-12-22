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
        unsigned next = kIdle;
        for (const Channel& channel : channels_) {
            if (channel.enabled && !halted_) {
                next = std::min(next, channel.counter + 1u);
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
            if (channel.counter >= cycles) {
                channel.counter -= cycles;
                continue;
            }
            channel.counter = channel.period >> shift_;
            channel.step = (channel.step + 1u) % (i == 2u ? 14u : 16u);
            if (i == 2u && channel.step == 0u) {
                saw_ = 0;
            } else if (i == 2u && channel.step % 2u == 0u) {
                saw_ = static_cast<u8>(saw_ + (channel.control & 0x3Fu));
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
    static constexpr unsigned kIdle = 1u << 16u;
    struct Channel {
        u8 control = 0;
        u16 period = 0;
        bool enabled = false;
        unsigned counter = 0;
        unsigned step = 0;
    };
    std::array<Channel, 3> channels_{};
    u8 saw_ = 0;
    bool halted_ = false;
    unsigned shift_ = 0;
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
        return std::min({clock_, pulses_[0].counter, pulses_[1].counter});
    }

    void advance(unsigned cycles) override {
        for (Pulse& pulse : pulses_) {
            pulse.counter -= cycles;
            if (pulse.counter == 0u) {
                pulse.counter = 2u * (pulse.period + 1u);
                pulse.step = (pulse.step + 1u) & 7u;
            }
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
            if (pulse.length > 0u && high) {
                sum += (pulse.control & 0x10u) != 0u ? pulse.control & 0x0Fu : pulse.decay;
            }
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
        return std::min({tones_[0].counter, tones_[1].counter, tones_[2].counter, noise_counter_,
                         envelope_counter_});
    }

    void advance(unsigned cycles) override {
        for (unsigned i = 0; i < 3u; ++i) {
            Tone& tone = tones_[i];
            tone.counter -= cycles;
            if (tone.counter == 0u) {
                tone.high = !tone.high;
                tone.counter = 16u * std::max(1u, registers_[2u * i]
                                                      | ((registers_[2u * i + 1u] & 0x0Fu) << 8u));
            }
        }
        noise_counter_ -= cycles;
        if (noise_counter_ == 0u) {
            noise_counter_ = 32u * std::max(1u, registers_[6] & 0x1Fu);
            noise_ = (noise_ >> 1u) | (((noise_ ^ (noise_ >> 3u)) & 1u) << 16u);
        }
        envelope_counter_ -= cycles;
        if (envelope_counter_ == 0u) {
            envelope_counter_ = envelope_period();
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

} // namespace

bool SoundChip::read(u16, u8&) {
    return false;
}

std::vector<std::unique_ptr<SoundChip>> make_sound_chips(unsigned bits) {
    std::vector<std::unique_ptr<SoundChip>> chips;
    if ((bits & kChipVrc6) != 0u) {
        chips.push_back(std::make_unique<Vrc6>());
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
