#include "audio/apu.hpp"

#include <algorithm>
#include <cmath>

namespace recca {

namespace {

constexpr u8 kLengthTable[32] = {
    10, 254, 20, 2, 40, 4, 80, 6,
    160, 8, 60, 10, 14, 12, 26, 14,
    12, 16, 24, 18, 48, 20, 96, 22,
    192, 24, 72, 26, 16, 28, 32, 30,
};

constexpr u8 kDutyTable[4][8] = {
    {0, 0, 0, 0, 0, 0, 0, 1},
    {0, 0, 0, 0, 0, 0, 1, 1},
    {0, 0, 0, 0, 1, 1, 1, 1},
    {1, 1, 1, 1, 1, 1, 0, 0},
};

constexpr u8 kTriangleTable[32] = {
    15, 14, 13, 12, 11, 10, 9, 8,
    7, 6, 5, 4, 3, 2, 1, 0,
    0, 1, 2, 3, 4, 5, 6, 7,
    8, 9, 10, 11, 12, 13, 14, 15,
};

constexpr u16 kNoisePeriodTable[16] = {
    4, 8, 16, 32, 64, 96, 128, 160,
    202, 254, 380, 508, 762, 1016, 2034, 4068,
};

constexpr u16 kDmcRateTable[16] = {
    428, 380, 340, 320, 286, 254, 226, 214,
    190, 160, 142, 128, 106, 84, 72, 54,
};

// The console for Europe has a slower CPU clock, and other tables to make up for it.
constexpr u16 kPalNoisePeriodTable[16] = {
    4, 8, 14, 30, 60, 88, 118, 148,
    188, 236, 354, 472, 708, 944, 1890, 3778,
};

constexpr u16 kPalDmcRateTable[16] = {
    398, 354, 316, 298, 276, 236, 210, 198,
    176, 148, 132, 118, 98, 78, 66, 50,
};

// Cycles of the frame sequencer's four steps, and of the last one in its longer mode.
constexpr unsigned kSequence[2][5] = {{7457u, 14913u, 22371u, 29829u, 37281u},
                                      {8313u, 16627u, 24939u, 33253u, 41565u}};

// Windowed-sinc low-pass for the oversampled signal, cut off at 20 kHz.
template <std::size_t kTaps>
std::array<float, kTaps / 2u> make_low_pass(double cutoff) {
    constexpr double kPi = 3.14159265358979323846;
    std::array<double, kTaps> filter{};
    double sum = 0.0;
    for (std::size_t tap = 0; tap < kTaps; ++tap) {
        const double x = static_cast<double>(tap) - static_cast<double>(kTaps - 1u) / 2.0;
        const double angle = 2.0 * kPi * static_cast<double>(tap)
            / static_cast<double>(kTaps - 1u);
        const double window = 0.42 - 0.5 * std::cos(angle) + 0.08 * std::cos(2.0 * angle);
        const double sinc = x == 0.0 ? 2.0 * cutoff : std::sin(2.0 * kPi * cutoff * x) / (kPi * x);
        filter[tap] = sinc * window;
        sum += filter[tap];
    }
    std::array<float, kTaps / 2u> half{}; // the other half is its mirror image
    for (std::size_t tap = 0; tap < half.size(); ++tap) {
        half[tap] = static_cast<float>(filter[tap] / sum);
    }
    return half;
}

// How loud each channel is on the left and the right; a centered one is 1.0 on both.
constexpr double kPan[static_cast<int>(StereoMix::kCount)][Apu::kChannels][2] = {
    {{1.0, 1.0}, {1.0, 1.0}, {1.0, 1.0}, {1.0, 1.0}, {1.0, 1.0}},
    {{1.2, 0.6}, {0.6, 1.2}, {1.0, 1.0}, {0.8, 1.1}, {1.0, 1.0}},
    {{1.4, 0.0}, {0.0, 1.4}, {1.4, 0.0}, {0.0, 1.4}, {1.0, 1.0}},
    {{1.4, 0.0}, {1.4, 0.0}, {0.0, 1.4}, {0.0, 1.4}, {0.0, 1.4}},
};

constexpr double kPalClockRatio = 1789773.0 / 1662607.0;

// The longest time in cycles for which a sliding level counts as constant: one
// output sample.
constexpr unsigned kSmallStep = 36;

// The console's two mixers.  A sum of channels gets quieter the louder it is.
double mix_pulses(double sum) {
    return sum > 0.0 ? 95.88 * sum / (8128.0 + 100.0 * sum) : 0.0;
}

double mix_others(double sum) {
    return sum > 0.0 ? 159.79 * sum / (1.0 + 100.0 * sum) : 0.0;
}

} // namespace

Apu::Apu() {
    power_on();
}

void Apu::power_on() {
    pulse_.fill(PulseChannel{});
    triangle_ = TriangleChannel{};
    noise_ = NoiseChannel{};
    dmc_ = DmcChannel{};
    channel_enabled_.fill(false);
    mode5_ = false;
    irq_inhibit_ = false;
    frame_irq_ = false;
    frame_cycle_ = 0;
    pulse_phase_ = 0;
    resample_accum_ = 0.0;
    resample_count_ = 0;
    filter_position_ = 0;
    filter_phase_ = 0;
    side_.fill(Side{});
    soft_noise_level_ = 0.0;
    volumes_.fill(0.0);
    mix_known_ = false;
    volumes_move_ = false;
    samples_.clear();
}

void Apu::set_prg_reader(std::function<u8(u16)> reader) {
    prg_reader_ = std::move(reader);
}

void Apu::write(u16 addr, u8 value) {
    volumes_move_ = options_.no_pops; // perhaps; follow_volumes() finds out
    switch (addr) {
    case 0x4000u:
    case 0x4004u: {
        PulseChannel& p = pulse_[addr == 0x4000u ? 0 : 1];
        p.duty = static_cast<u8>(value >> 6u);
        p.envelope_loop = (value & 0x20u) != 0u;
        p.length_halt = (value & 0x20u) != 0u;
        p.constant_volume = (value & 0x10u) != 0u;
        p.envelope_period = static_cast<u8>(value & 0x0Fu);
        break;
    }
    case 0x4001u:
    case 0x4005u: {
        PulseChannel& p = pulse_[addr == 0x4001u ? 0 : 1];
        p.sweep_enabled = (value & 0x80u) != 0u;
        p.sweep_period = static_cast<u8>((value >> 4u) & 0x07u);
        p.sweep_negate = (value & 0x08u) != 0u;
        p.sweep_shift = static_cast<u8>(value & 0x07u);
        p.sweep_reload = true;
        break;
    }
    case 0x4002u:
    case 0x4006u: {
        PulseChannel& p = pulse_[addr == 0x4002u ? 0 : 1];
        p.timer = static_cast<u16>((p.timer & 0x0700u) | value);
        break;
    }
    case 0x4003u:
    case 0x4007u: {
        const int index = addr == 0x4003u ? 0 : 1;
        PulseChannel& p = pulse_[index];
        p.timer = static_cast<u16>((p.timer & 0x00FFu) | ((static_cast<u16>(value) & 0x07u) << 8u));
        p.duty_step = 0;
        if (channel_enabled_[static_cast<std::size_t>(index)]) {
            p.length = kLengthTable[value >> 3u];
        }
        p.envelope_start = true;
        break;
    }
    case 0x4008u:
        triangle_.linear_control = (value & 0x80u) != 0u;
        triangle_.length_halt = (value & 0x80u) != 0u;
        triangle_.linear_reload_value = static_cast<u8>(value & 0x7Fu);
        break;
    case 0x400Au:
        triangle_.timer = static_cast<u16>((triangle_.timer & 0x0700u) | value);
        break;
    case 0x400Bu:
        triangle_.timer = static_cast<u16>((triangle_.timer & 0x00FFu)
            | ((static_cast<u16>(value) & 0x07u) << 8u));
        triangle_.linear_reload = true;
        if (channel_enabled_[2]) {
            triangle_.length = kLengthTable[value >> 3u];
        }
        break;
    case 0x400Cu:
        noise_.envelope_loop = (value & 0x20u) != 0u;
        noise_.length_halt = (value & 0x20u) != 0u;
        noise_.constant_volume = (value & 0x10u) != 0u;
        noise_.envelope_period = static_cast<u8>(value & 0x0Fu);
        break;
    case 0x400Eu:
        noise_.mode = (value & 0x80u) != 0u;
        noise_.period_index = static_cast<u8>(value & 0x0Fu);
        break;
    case 0x400Fu:
        if (channel_enabled_[3]) {
            noise_.length = kLengthTable[value >> 3u];
        }
        noise_.envelope_start = true;
        break;
    case 0x4010u:
        dmc_.irq_enable = (value & 0x80u) != 0u;
        dmc_.loop = (value & 0x40u) != 0u;
        dmc_.rate_index = static_cast<u8>(value & 0x0Fu);
        break;
    case 0x4011u:
        dmc_.output_level = static_cast<u8>(value & 0x7Fu);
        break;
    case 0x4012u:
        dmc_.sample_address = static_cast<u16>(0xC000u + static_cast<u16>(value) * 64u);
        break;
    case 0x4013u:
        dmc_.sample_length = static_cast<u16>(static_cast<u16>(value) * 16u + 1u);
        break;
    case 0x4015u:
        channel_enabled_[0] = (value & 0x01u) != 0u;
        channel_enabled_[1] = (value & 0x02u) != 0u;
        channel_enabled_[2] = (value & 0x04u) != 0u;
        channel_enabled_[3] = (value & 0x08u) != 0u;
        if (!channel_enabled_[0]) {
            pulse_[0].length = 0;
        }
        if (!channel_enabled_[1]) {
            pulse_[1].length = 0;
        }
        if (!channel_enabled_[2]) {
            triangle_.length = 0;
        }
        if (!channel_enabled_[3]) {
            noise_.length = 0;
        }
        dmc_.irq_flag = false;
        if ((value & 0x10u) == 0u) {
            dmc_.bytes_remaining = 0; // what was fetched already still plays
        } else if (dmc_.bytes_remaining == 0) {
            restart_dmc();
        }
        break;
    case 0x4017u:
        mode5_ = (value & 0x80u) != 0u;
        irq_inhibit_ = (value & 0x40u) != 0u;
        frame_cycle_ = 0;
        if (irq_inhibit_) {
            frame_irq_ = false;
        }
        break;
    default:
        break;
    }
}

u8 Apu::read_status() {
    u8 status = 0;
    if (pulse_[0].length > 0) {
        status = static_cast<u8>(status | 0x01u);
    }
    if (pulse_[1].length > 0) {
        status = static_cast<u8>(status | 0x02u);
    }
    if (triangle_.length > 0) {
        status = static_cast<u8>(status | 0x04u);
    }
    if (noise_.length > 0) {
        status = static_cast<u8>(status | 0x08u);
    }
    if (dmc_.bytes_remaining > 0) {
        status = static_cast<u8>(status | 0x10u);
    }
    if (frame_irq_) {
        status = static_cast<u8>(status | 0x40u);
    }
    if (dmc_.irq_flag) {
        status = static_cast<u8>(status | 0x80u);
    }
    frame_irq_ = false;
    dmc_.irq_flag = false;
    return status;
}

void Apu::restart_dmc() {
    dmc_.current_address = dmc_.sample_address;
    dmc_.bytes_remaining = dmc_.sample_length;
    if (dmc_.buffer_empty) {
        fetch_dmc_byte();
    }
}

void Apu::fetch_dmc_byte() {
    if (dmc_.bytes_remaining == 0) {
        return;
    }
    const u8 byte = prg_reader_ ? prg_reader_(dmc_.current_address) : 0;
    dmc_.sample_buffer = byte;
    dmc_.buffer_empty = false;
    if (dmc_.current_address == 0xFFFFu) {
        dmc_.current_address = 0x8000u;
    } else {
        dmc_.current_address = static_cast<u16>(dmc_.current_address + 1u);
    }
    dmc_.bytes_remaining = static_cast<u16>(dmc_.bytes_remaining - 1u);
    if (dmc_.bytes_remaining == 0) {
        if (dmc_.loop) {
            dmc_.current_address = dmc_.sample_address;
            dmc_.bytes_remaining = dmc_.sample_length;
        } else if (dmc_.irq_enable) {
            dmc_.irq_flag = true;
        }
    }
}

void Apu::clock_dmc_timer() {
    if (dmc_.timer_counter > 1u) {
        --dmc_.timer_counter;
        return;
    }
    dmc_.timer_counter = dmc_rate();

    if (dmc_.bits_remaining == 0 && !dmc_.buffer_empty) {
        dmc_.shift = dmc_.sample_buffer;
        dmc_.buffer_empty = true;
        dmc_.bits_remaining = 8;
    }
    if (dmc_.bits_remaining > 0) {
        const u8 bit = static_cast<u8>(dmc_.shift & 0x01u);
        dmc_.shift = static_cast<u8>(dmc_.shift >> 1u);
        --dmc_.bits_remaining;
        if (bit != 0u) {
            if (dmc_.output_level <= 125u) {
                dmc_.output_level = static_cast<u8>(dmc_.output_level + 2u);
            }
        } else if (dmc_.output_level >= 2u) {
            dmc_.output_level = static_cast<u8>(dmc_.output_level - 2u);
        }
    }
    if (dmc_.buffer_empty && dmc_.bytes_remaining > 0) {
        fetch_dmc_byte();
    }
}

// Each of these moves one channel on by any number of clocks of its timer.

void Apu::advance_pulse(PulseChannel& channel, unsigned clocks) {
    if (clocks <= channel.timer_counter) {
        channel.timer_counter = static_cast<u16>(channel.timer_counter - clocks);
        return;
    }
    const unsigned period = channel.timer + 1u;
    const unsigned after = clocks - channel.timer_counter - 1u; // the first new step
    const unsigned steps = 1u + (after < period ? 0u : after / period);
    channel.timer_counter = static_cast<u16>(channel.timer - (after < period ? after : after % period));
    channel.duty_step = static_cast<u8>((channel.duty_step + 7u * (steps & 7u)) & 0x07u);
}

// A silent triangle stops where it is.  Its output keeps that level, so notes start and
// end without a click.
bool Apu::triangle_moves() const {
    return triangle_.length > 0u && triangle_.linear_counter > 0u && triangle_.timer >= 2u;
}

void Apu::advance_triangle(unsigned clocks) {
    if (clocks <= triangle_.timer_counter) {
        triangle_.timer_counter = static_cast<u16>(triangle_.timer_counter - clocks);
        return;
    }
    const unsigned period = triangle_.timer + 1u;
    const unsigned after = clocks - triangle_.timer_counter - 1u;
    const unsigned steps = 1u + (after < period ? 0u : after / period);
    triangle_.timer_counter =
        static_cast<u16>(triangle_.timer - (after < period ? after : after % period));
    if (triangle_moves()) {
        triangle_.step = static_cast<u8>((triangle_.step + steps) & 0x1Fu);
    }
}

void Apu::advance_noise(unsigned clocks) {
    while (clocks >= std::max<unsigned>(noise_.timer_counter, 1u)) {
        clocks -= std::max<unsigned>(noise_.timer_counter, 1u);
        noise_.timer_counter =
            pal_ ? kPalNoisePeriodTable[noise_.period_index] : kNoisePeriodTable[noise_.period_index];
        const unsigned tap = noise_.mode ? 6u : 1u;
        const unsigned feedback = (noise_.lfsr & 0x01u) ^ ((noise_.lfsr >> tap) & 0x01u);
        noise_.lfsr = static_cast<u16>((noise_.lfsr >> 1u) | (feedback << 14u));
    }
    noise_.timer_counter = static_cast<u16>(noise_.timer_counter - clocks);
}

void Apu::clock_envelope(PulseChannel& channel) {
    if (channel.envelope_start) {
        channel.envelope_start = false;
        channel.decay_level = 15;
        channel.envelope_divider = channel.envelope_period;
    } else if (channel.envelope_divider == 0u) {
        channel.envelope_divider = channel.envelope_period;
        if (channel.decay_level > 0u) {
            --channel.decay_level;
        } else if (channel.envelope_loop) {
            channel.decay_level = 15;
        }
    } else {
        --channel.envelope_divider;
    }
}

void Apu::clock_envelope(NoiseChannel& channel) {
    if (channel.envelope_start) {
        channel.envelope_start = false;
        channel.decay_level = 15;
        channel.envelope_divider = channel.envelope_period;
    } else if (channel.envelope_divider == 0u) {
        channel.envelope_divider = channel.envelope_period;
        if (channel.decay_level > 0u) {
            --channel.decay_level;
        } else if (channel.envelope_loop) {
            channel.decay_level = 15;
        }
    } else {
        --channel.envelope_divider;
    }
}

void Apu::clock_length(PulseChannel& channel) {
    if (!channel.length_halt && channel.length > 0u) {
        --channel.length;
    }
}

void Apu::clock_length(NoiseChannel& channel) {
    if (!channel.length_halt && channel.length > 0u) {
        --channel.length;
    }
}

void Apu::clock_triangle_length() {
    if (!triangle_.length_halt && triangle_.length > 0u) {
        --triangle_.length;
    }
}

int Apu::pulse_sweep_target(const PulseChannel& channel, int channel_index) const {
    const int change = static_cast<int>(channel.timer >> channel.sweep_shift);
    if (channel.sweep_negate) {
        return static_cast<int>(channel.timer) - change - (channel_index == 0 ? 1 : 0);
    }
    return static_cast<int>(channel.timer) + change;
}

bool Apu::pulse_muted(const PulseChannel& channel, int channel_index) const {
    if (channel.timer < 8u) {
        return true;
    }
    // The chip checks the sweep's target even while the sweep is off.
    return !channel.sweep_negate && pulse_sweep_target(channel, channel_index) > 0x7FF;
}

void Apu::clock_sweep(PulseChannel& channel, int channel_index) {
    if (channel.sweep_divider == 0u) {
        if (channel.sweep_enabled && channel.sweep_shift > 0u
            && !pulse_muted(channel, channel_index)) {
            const int target = pulse_sweep_target(channel, channel_index);
            if (target >= 0 && target <= 0x7FF) {
                channel.timer = static_cast<u16>(target);
            }
        }
        channel.sweep_divider = channel.sweep_period;
        channel.sweep_reload = false;
    } else {
        --channel.sweep_divider;
        if (channel.sweep_reload) {
            channel.sweep_divider = channel.sweep_period;
            channel.sweep_reload = false;
        }
    }
}

void Apu::clock_quarter_frame() {
    volumes_move_ = options_.no_pops;
    clock_envelope(pulse_[0]);
    clock_envelope(pulse_[1]);
    if (triangle_.linear_reload) {
        triangle_.linear_counter = triangle_.linear_reload_value;
    } else if (triangle_.linear_counter > 0u) {
        --triangle_.linear_counter;
    }
    if (!triangle_.linear_control) {
        triangle_.linear_reload = false;
    }
    clock_envelope(noise_);
}

void Apu::clock_half_frame() {
    clock_length(pulse_[0]);
    clock_length(pulse_[1]);
    clock_triangle_length();
    clock_length(noise_);
    clock_sweep(pulse_[0], 0);
    clock_sweep(pulse_[1], 1);
}

unsigned Apu::pulse_duty(const PulseChannel& channel) const {
    const unsigned duty = channel.duty & 0x03u;
    return options_.swapped_duty && (duty == 1u || duty == 2u) ? 3u - duty : duty;
}

// Of the high part of the wave; 0 for a silent channel.
u8 Apu::pulse_volume(const PulseChannel& channel, int channel_index) const {
    if (!channel_enabled_[static_cast<std::size_t>(channel_index)] || channel.length == 0u
        || pulse_muted(channel, channel_index)) {
        return 0;
    }
    return channel.constant_volume ? channel.envelope_period : channel.decay_level;
}

u8 Apu::pulse_output(const PulseChannel& channel, int channel_index) const {
    return kDutyTable[pulse_duty(channel)][channel.duty_step & 0x07u] == 0u
        ? u8{0} : pulse_volume(channel, channel_index);
}

u8 Apu::triangle_output() const {
    return kTriangleTable[triangle_.step & 0x1Fu];
}

u8 Apu::noise_volume() const {
    if (!channel_enabled_[3] || noise_.length == 0u) {
        return 0;
    }
    return noise_.constant_volume ? noise_.envelope_period : noise_.decay_level;
}

u8 Apu::noise_output() const {
    return (noise_.lfsr & 0x01u) != 0u ? u8{0} : noise_volume();
}

bool Apu::dmc_playing() const {
    return dmc_.bytes_remaining > 0u || !dmc_.buffer_empty || dmc_.bits_remaining > 0u;
}

u8 Apu::dmc_output() const {
    return dmc_.output_level; // stays after a sample ends
}

const std::array<float, Apu::kFilterTaps / 2u>& Apu::low_pass_filter() {
    static const auto filter =
        make_low_pass<kFilterTaps>(20000.0 / (kSampleRate * static_cast<double>(kOversample)));
    return filter;
}

void Apu::set_gains(double music, double effects) {
    music_gain_ = music;
    effect_gain_ = effects;
}

void Apu::set_channel_effect(unsigned channel, bool effect) {
    channel_effect_[channel] = effect;
}

void Apu::set_channel_options(const ChannelOptions& options) {
    const unsigned sides = options.stereo == StereoMix::kOff ? 1u : 2u;
    if (sides != sides_) {
        // Both speakers go on from the sound that was in the middle.
        side_[1] = side_[0];
        samples_ = sides == 2u ? take_stereo() : take_samples();
        sides_ = sides;
    }
    options_ = options;
    update_side_gains();
}

void Apu::update_side_gains() {
    mix_known_ = false;
    for (unsigned side = 0; side < side_gain_.size(); ++side) {
        for (unsigned channel = 0; channel < kChannels; ++channel) {
            side_gain_[side][channel] = channel_gain_[channel]
                * kPan[static_cast<int>(options_.stereo)][channel][side];
        }
    }
}

// The output, or a point on the straight line from it to the next step.
double Apu::triangle_level(unsigned cycles_later) const {
    const double level = triangle_output();
    if (!options_.smooth_triangle || triangle_.length == 0u || triangle_.linear_counter == 0u
        || triangle_.timer < 2u) {
        return level;
    }
    const double next = kTriangleTable[(triangle_.step + 1u) & 0x1Fu];
    const double done = 1.0
        - (static_cast<double>(triangle_.timer_counter) - 0.5 * cycles_later)
        / static_cast<double>(triangle_.timer + 1u);
    return level + (next - level) * std::clamp(done, 0.0, 1.0);
}

double Apu::noise_level() const {
    return options_.soft_noise ? soft_noise_level_ : sharp_noise_level();
}

double Apu::sharp_noise_level() const {
    if (options_.no_pops) {
        return (noise_.lfsr & 0x01u) != 0u ? 0.0 : volumes_[2];
    }
    return static_cast<double>(noise_output());
}

void Apu::follow_volumes(unsigned cycles) {
    constexpr double kCycles = 1200.0; // two thirds of a millisecond
    const double part = std::min(static_cast<double>(cycles) / kCycles, 1.0);
    const std::array<double, 3> targets{static_cast<double>(pulse_volume(pulse_[0], 0)),
                                        static_cast<double>(pulse_volume(pulse_[1], 1)),
                                        static_cast<double>(noise_volume())};
    volumes_move_ = false;
    if (targets == volumes_) {
        return;
    }
    mix_known_ = false;
    for (std::size_t index = 0; index < targets.size(); ++index) {
        const double distance = targets[index] - volumes_[index];
        if (std::fabs(distance) < 0.01) {
            volumes_[index] = targets[index];
        } else {
            volumes_[index] += part * distance;
            volumes_move_ = true;
        }
    }
}

Apu::Levels Apu::mix_console(unsigned cycles) const {
    constexpr double kNoiseScale = 1.0 / 12241.0;
    constexpr std::array<double, 4> kHighPart{0.125, 0.25, 0.5, 0.75}; // of kDutyTable
    std::array<double, 2> pulse{static_cast<double>(pulse_output(pulse_[0], 0)),
                                static_cast<double>(pulse_output(pulse_[1], 1))};
    const double triangle = triangle_level(cycles) / 8227.0;
    const double noise = noise_level() * kNoiseScale;
    const double dmc = static_cast<double>(dmc_output()) / 22638.0;
    std::array<double, 2> pulse_middle{};
    double noise_middle = 0.0;
    if (options_.no_pops) {
        for (unsigned index = 0; index < pulse_.size(); ++index) {
            const unsigned duty = pulse_duty(pulse_[index]);
            pulse[index] = kDutyTable[duty][pulse_[index].duty_step & 0x07u] * volumes_[index];
            pulse_middle[index] = kHighPart[duty] * volumes_[index];
        }
        noise_middle = 0.5 * volumes_[2] * kNoiseScale;
    }
    Levels levels{};
    for (unsigned side = 0; side < sides_; ++side) {
        const std::array<double, kChannels>& gain = side_gain_[side];
        const double others = triangle * gain[2] + dmc * gain[4];
        double level = mix_pulses(pulse[0] * gain[0] + pulse[1] * gain[1])
            + mix_others(others + noise * gain[3]);
        if (options_.no_pops) {
            level -= mix_pulses(pulse_middle[0] * gain[0] + pulse_middle[1] * gain[1])
                + mix_others(others + noise_middle * gain[3]) - mix_others(others);
        }
        levels[side] = level;
    }
    return levels;
}

// Everything that the console's own mix depends on while no level is sliding.
std::uint64_t Apu::mix_key() const {
    std::uint64_t key = triangle_.step;
    const auto add = [&key](unsigned value, unsigned bits) { key = (key << bits) | value; };
    for (unsigned index = 0; index < pulse_.size(); ++index) {
        const PulseChannel& channel = pulse_[index];
        const unsigned duty = pulse_duty(channel);
        add(duty, 2u);
        add(kDutyTable[duty][channel.duty_step & 0x07u], 1u);
        add(pulse_volume(channel, static_cast<int>(index)), 4u);
    }
    add(noise_volume(), 4u);
    add(noise_.lfsr & 0x01u, 1u);
    add(dmc_.output_level, 7u);
    return key;
}

// Most events belong to an extra chip or to one channel, so the mix is often still the same.
const Apu::Levels& Apu::mix_levels(unsigned cycles) {
    // Scale like Mesen's NesSoundMixer (classic nonlinear mix * 4 * 5000,
    // stored as 16-bit PCM) so captures from both emulators share a level.
    constexpr double kOutputScale = 4.0 * 5000.0 / 32768.0;
    const std::uint64_t key = mix_key();
    if (!mix_known_ || key != mix_key_ || needs_small_steps()) {
        console_levels_ = mix_console(cycles);
        mix_key_ = key;
        mix_known_ = true;
    }
    double extra = 0.0;
    for (const SoundChip* chip : extra_chips_) {
        extra += chip->level();
    }
    for (unsigned side = 0; side < sides_; ++side) {
        levels_[side] = (console_levels_[side] + extra) * kOutputScale;
    }
    return levels_;
}

void Apu::clock_frame_sequencer() {
    ++frame_cycle_;
    const unsigned* const steps = kSequence[pal_ ? 1 : 0];
    const unsigned last = steps[mode5_ ? 4 : 3];
    if (frame_cycle_ == steps[0] || frame_cycle_ == steps[2]) {
        clock_quarter_frame();
    } else if (frame_cycle_ == steps[1]) {
        clock_quarter_frame();
        clock_half_frame();
    } else if (frame_cycle_ == last) {
        clock_quarter_frame();
        clock_half_frame();
        if (!mode5_ && !irq_inhibit_) {
            frame_irq_ = true;
        }
    } else if (frame_cycle_ > last) {
        frame_cycle_ = 0;
    }
}

unsigned Apu::next_sequencer_cycle() const {
    const unsigned* const steps = kSequence[pal_ ? 1 : 0];
    for (const unsigned step : {steps[0], steps[1], steps[2], steps[mode5_ ? 4 : 3]}) {
        if (frame_cycle_ < step) {
            return step - frame_cycle_;
        }
    }
    return 1;
}

// Cycles until the first one that can change the output or a sequencer step.  Channels that
// cannot be heard do not count: many tunes leave one at the highest pitch, where it would
// have something to do in every cycle.
unsigned Apu::cycles_to_next_event() const {
    unsigned next = next_sequencer_cycle();
    const unsigned pulse_first = pulse_phase_ != 0u ? 1u : 2u;
    for (unsigned index = 0; index < pulse_.size(); ++index) {
        const PulseChannel& p = pulse_[index];
        if (pulse_volume(p, static_cast<int>(index)) == 0u
            && (!options_.no_pops || volumes_[index] == 0.0)) {
            continue;
        }
        const u8* const duty = kDutyTable[pulse_duty(p)];
        unsigned clocks = p.timer_counter;
        for (unsigned step = 7; step > 0u; --step) { // until the wave goes up or down
            if (duty[(p.duty_step + step) & 0x07u] != duty[p.duty_step & 0x07u]) {
                break;
            }
            clocks += p.timer + 1u;
        }
        next = std::min(next, pulse_first + 2u * clocks);
    }
    if (triangle_moves()) {
        next = std::min(next, triangle_.timer_counter + 1u);
    }
    if (noise_volume() != 0u || (options_.no_pops && volumes_[2] != 0.0)) {
        next = std::min(next, std::max<unsigned>(noise_.timer_counter, 1u));
    }
    if (dmc_playing()) {
        next = std::min(next, std::max<unsigned>(dmc_.timer_counter, 1u));
    }
    for (const SoundChip* chip : extra_chips_) {
        next = std::min(next, chip->cycles_to_next_event());
    }
    return next;
}

// Move everything on, but not past the next event of the sequencer or of the samples.
void Apu::skip_cycles(unsigned cycles) {
    const unsigned pulse_clocks = (cycles + pulse_phase_) / 2u;
    pulse_phase_ = (pulse_phase_ + cycles) & 1u;
    for (PulseChannel& p : pulse_) {
        advance_pulse(p, pulse_clocks);
    }
    advance_triangle(cycles);
    advance_noise(cycles);
}

void Apu::skip_quiet_cycles(unsigned cycles) {
    skip_cycles(cycles);
    // Without a sample its timer goes on, so it may start over in between.
    const unsigned left = std::max<unsigned>(dmc_.timer_counter, 1u);
    const unsigned rate = dmc_rate();
    dmc_.timer_counter =
        static_cast<u16>(cycles < left ? left - cycles : rate - (cycles - left) % rate);
    frame_cycle_ += cycles;
}

void Apu::clock_event_cycle() {
    skip_cycles(1u);
    clock_dmc_timer();
    clock_frame_sequencer();
}

void Apu::advance_extras(unsigned cycles) {
    for (SoundChip* chip : extra_chips_) {
        chip->advance(cycles);
    }
    if (options_.soft_noise) {
        constexpr double kCycles = 60.0; // a low-pass at about 5 kHz
        const double part = static_cast<double>(cycles) / kCycles;
        // Nearly 1 - exp(-part); part stays below 1.
        soft_noise_level_ += part * (1.0 - part * (0.5 - part / 6.0))
            * (sharp_noise_level() - soft_noise_level_);
    }
    if (options_.no_pops) {
        follow_volumes(cycles);
    }
}

// Average the mix over each output sample's CPU cycles.
void Apu::accumulate(const Levels& levels, unsigned cycles) {
    while (cycles > 0u) {
        const double needed = (1.0 - resample_accum_) * cycles_per_sample_;
        const auto whole = static_cast<unsigned>(std::max(needed, 0.0));
        const unsigned until_sample = std::max(whole + (whole < needed ? 1u : 0u), 1u);
        const unsigned count = std::min(cycles, until_sample);
        for (unsigned side = 0; side < sides_; ++side) {
            side_[side].resample_sum += levels[side] * count;
        }
        resample_count_ += count;
        resample_accum_ += resample_step_ * count;
        cycles -= count;
        if (count < until_sample) {
            return;
        }
        resample_accum_ -= 1.0;
        filter_samples();
        resample_count_ = 0;
    }
}

// Low-pass the oversampled signal and keep one sample of kOversample.  Without the
// filter, tones above 24 kHz come back as rough, wrong notes.
void Apu::filter_samples() {
    const std::size_t taps = kFilterTaps;
    for (unsigned index = 0; index < sides_; ++index) {
        Side& side = side_[index];
        const auto value =
            static_cast<float>(side.resample_sum / static_cast<double>(resample_count_));
        side.resample_sum = 0.0;
        side.filter_history[filter_position_] = value;
        side.filter_history[filter_position_ + taps] = value; // so that a window never wraps
    }
    filter_position_ = (filter_position_ + 1u) % taps;
    if (++filter_phase_ < kOversample) {
        return;
    }
    filter_phase_ = 0;
    const std::array<float, kFilterTaps / 2u>& filter = low_pass_filter();
    for (unsigned index = 0; index < sides_; ++index) {
        Side& side = side_[index];
        // Four sums at a time, which a processor can do at once
        const float* const first = &side.filter_history[filter_position_];
        const float* const last = first + taps - 1u;
        std::array<float, 4> sums{};
        for (std::size_t tap = 0; tap < filter.size(); tap += 4u) {
            for (std::size_t lane = 0; lane < 4u; ++lane) {
                sums[lane] += filter[tap + lane] * (first[tap + lane] + *(last - tap - lane));
            }
        }
        const double level = static_cast<double>((sums[0] + sums[1]) + (sums[2] + sums[3]));
        // AC-couple the mix; the NES output stage and Mesen's blip buffer
        // both remove the DC offset of the nonlinear channel mix.
        constexpr double kDcPole = (511.0 / 512.0) * (511.0 / 512.0);
        side.dc_previous_output =
            kDcPole * (side.dc_previous_output + level - side.dc_previous_input);
        side.dc_previous_input = level;
        samples_.push_back(static_cast<float>(side.dc_previous_output));
    }
    ramp_gains();
}

// Follow a change of loudness over about 5 ms.  A sudden change would click,
// because a silent triangle or DMC channel still holds a level.
void Apu::ramp_gains() {
    constexpr double kStep = 1.0 / 240.0;
    bool changed = false;
    for (unsigned channel = 0; channel < kChannels; ++channel) {
        const double target = channel_effect_[channel] ? effect_gain_ : music_gain_;
        const double distance = target - channel_gain_[channel];
        if (distance == 0.0) {
            continue;
        }
        changed = true;
        channel_gain_[channel] =
            std::fabs(distance) <= kStep ? target
                                         : channel_gain_[channel] + std::copysign(kStep, distance);
    }
    if (changed) {
        update_side_gains();
    }
}

u16 Apu::dmc_rate() const {
    return pal_ ? kPalDmcRateTable[dmc_.rate_index] : kDmcRateTable[dmc_.rate_index];
}

void Apu::set_pal(bool pal) {
    pal_ = pal;
    set_rate_scale(1.0);
}

void Apu::set_rate_scale(double scale) {
    resample_step_ = kResampleStep * scale * (pal_ ? kPalClockRatio : 1.0);
    cycles_per_sample_ = 1.0 / resample_step_;
}

void Apu::clock_cpu(unsigned cycles) {
    if (cycles == 0u) {
        return;
    }
    while (cycles > 0u) {
        const unsigned next = cycles_to_next_event();
        unsigned quiet = std::min(cycles, next - 1u);
        while (quiet > 0u) {
            const unsigned step = needs_small_steps() ? std::min(quiet, kSmallStep) : quiet;
            const Levels levels = mix_levels(step);
            skip_quiet_cycles(step);
            advance_extras(step);
            accumulate(levels, step);
            cycles -= step;
            quiet -= step;
        }
        if (cycles > 0u) {
            clock_event_cycle();
            advance_extras(1u);
            accumulate(mix_levels(1u), 1u);
            --cycles;
        }
    }
}

std::vector<float> Apu::take_samples() {
    std::vector<float> out;
    out.swap(samples_);
    if (sides_ == 2u) {
        for (std::size_t frame = 0; frame < out.size() / 2u; ++frame) {
            out[frame] = 0.5f * (out[2u * frame] + out[2u * frame + 1u]);
        }
        out.resize(out.size() / 2u);
    }
    return out;
}

std::vector<float> Apu::take_stereo() {
    std::vector<float> out;
    if (sides_ == 2u) {
        out.swap(samples_);
        return out;
    }
    out.reserve(samples_.size() * 2u);
    for (const float sample : samples_) {
        out.push_back(sample);
        out.push_back(sample);
    }
    samples_.clear();
    return out;
}

} // namespace recca
