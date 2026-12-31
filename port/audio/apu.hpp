#ifndef RECCA_AUDIO_APU_HPP
#define RECCA_AUDIO_APU_HPP

#include "audio/sound_chips.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

namespace recca {

using u8 = std::uint8_t;
using u16 = std::uint16_t;

// Where the channels are between the two speakers.
enum class StereoMix {
    kOff,
    kSoft,  // pulses and noise a little to the sides
    kWide,  // pulse 1 and triangle left, pulse 2 and noise right, samples in the middle
    kPins,  // pulses left, the rest right: the two sound outputs of the chip itself
    kCount
};

// Changes that no console has.  The default is the original sound.
struct ChannelOptions {
    StereoMix stereo = StereoMix::kOff;
    bool smooth_triangle = false; // straight lines in place of the 32 steps
    bool soft_noise = false;      // less hiss
    bool swapped_duty = false;    // like many console clones: 25% and 50% pulses swapped
    // Pulses and noise, in music and in sound effects, swing around the middle instead of
    // upwards from it, and their loudness changes within about a millisecond, so that the
    // speaker does not jump when a note starts, ends or is cut off by another sound.
    bool no_pops = false;

    bool operator==(const ChannelOptions& other) const {
        return stereo == other.stereo && smooth_triangle == other.smooth_triangle
            && soft_noise == other.soft_noise && swapped_duty == other.swapped_duty
            && no_pops == other.no_pops;
    }
};

// Cycle-driven Ricoh 2A03 APU (pulse 1/2, triangle, noise, DMC).
// The game's generated audio code writes $4000-$4017; this model turns those
// writes into a mono 48 kHz signal.  DMC sample bytes are read through the
// PRG callback, so the user's ROM supplies the sample data at runtime.
class Apu {
public:
    static constexpr unsigned kSampleRate = 48000;

    Apu();

    void power_on();
    void set_prg_reader(std::function<u8(u16)> reader);

    void write(u16 addr, u8 value);
    u8 read_status();
    void clock_cpu(unsigned cycles);

    // Return and clear all resampled mono samples in [-1, 1] since the last
    // call.  Samples are produced at kSampleRate.
    std::vector<float> take_samples();
    // The same as pairs of left and right.
    std::vector<float> take_stereo();
    std::size_t pending_samples() const { return samples_.size() / sides_; }

    void set_channel_options(const ChannelOptions& options);
    // Chips that play along.  The caller owns them, and they must outlive this object
    // and its copies.
    void set_extra_chips(std::vector<SoundChip*> chips) { extra_chips_ = std::move(chips); }

    // Scale the number of samples per emulated second (1.0 = exact).  A live
    // frontend nudges this to keep its output queue at a constant length.
    void set_rate_scale(double scale);
    // The European console: 1662607 cycles a second.  For music only.
    void set_pal(bool pal);

    // Loudness of the channels that play music and of those that play sound
    // effects, 1.0 = as recorded.  The caller says which is which.  Changes take
    // about 5 ms.
    static constexpr unsigned kChannels = 5; // pulse 1, pulse 2, triangle, noise, DMC
    void set_gains(double music, double effects);
    void set_channel_effect(unsigned channel, bool effect);

    // The registers and counters of the chip, for a saved state.  The filters are not in it.
    template <class Io>
    void visit_state(Io& io) {
        for (PulseChannel& pulse : pulse_) {
            io(pulse.timer);
            io(pulse.timer_counter);
            io(pulse.duty);
            io(pulse.duty_step);
            io(pulse.length);
            io(pulse.length_halt);
            io(pulse.envelope_loop);
            io(pulse.constant_volume);
            io(pulse.envelope_period);
            io(pulse.envelope_divider);
            io(pulse.decay_level);
            io(pulse.envelope_start);
            io(pulse.sweep_enabled);
            io(pulse.sweep_period);
            io(pulse.sweep_shift);
            io(pulse.sweep_negate);
            io(pulse.sweep_reload);
            io(pulse.sweep_divider);
        }
        io(triangle_.timer);
        io(triangle_.timer_counter);
        io(triangle_.step);
        io(triangle_.length);
        io(triangle_.linear_counter);
        io(triangle_.linear_reload_value);
        io(triangle_.length_halt);
        io(triangle_.linear_control);
        io(triangle_.linear_reload);
        io(noise_.timer_counter);
        io(noise_.lfsr);
        io(noise_.period_index);
        io(noise_.length);
        io(noise_.mode);
        io(noise_.length_halt);
        io(noise_.envelope_loop);
        io(noise_.constant_volume);
        io(noise_.envelope_period);
        io(noise_.envelope_divider);
        io(noise_.decay_level);
        io(noise_.envelope_start);
        io(dmc_.timer_counter);
        io(dmc_.sample_address);
        io(dmc_.sample_length);
        io(dmc_.current_address);
        io(dmc_.bytes_remaining);
        io(dmc_.sample_buffer);
        io(dmc_.shift);
        io(dmc_.bits_remaining);
        io(dmc_.output_level);
        io(dmc_.rate_index);
        io(dmc_.buffer_empty);
        io(dmc_.loop);
        io(dmc_.irq_enable);
        io(dmc_.irq_flag);
        for (bool& enabled : channel_enabled_) {
            io(enabled);
        }
        io(mode5_);
        io(irq_inhibit_);
        io(frame_irq_);
        io(frame_cycle_);
        io(pulse_phase_);
    }

private:
    static constexpr unsigned kCpuClockHz = 1789773;
    static constexpr unsigned kOversample = 4;
    static constexpr std::size_t kFilterTaps = 96;
    static constexpr double kResampleStep = static_cast<double>(kSampleRate)
        * static_cast<double>(kOversample) / static_cast<double>(kCpuClockHz);

    struct PulseChannel {
        u16 timer = 0;
        u16 timer_counter = 0;
        u8 duty = 0;
        u8 duty_step = 0;
        u8 length = 0;
        bool length_halt = false;
        bool envelope_loop = false;
        bool constant_volume = false;
        u8 envelope_period = 0;
        u8 envelope_divider = 0;
        u8 decay_level = 0;
        bool envelope_start = false;
        bool sweep_enabled = false;
        u8 sweep_period = 0;
        u8 sweep_shift = 0;
        bool sweep_negate = false;
        bool sweep_reload = false;
        u8 sweep_divider = 0;
    };

    struct TriangleChannel {
        u16 timer = 0;
        u16 timer_counter = 0;
        u8 step = 0;
        u8 length = 0;
        u8 linear_counter = 0;
        u8 linear_reload_value = 0;
        bool length_halt = false;
        bool linear_control = false;
        bool linear_reload = false;
    };

    struct NoiseChannel {
        u16 timer_counter = 0;
        u16 lfsr = 1;
        u8 period_index = 0;
        u8 length = 0;
        bool mode = false;
        bool length_halt = false;
        bool envelope_loop = false;
        bool constant_volume = false;
        u8 envelope_period = 0;
        u8 envelope_divider = 0;
        u8 decay_level = 0;
        bool envelope_start = false;
    };

    struct DmcChannel {
        u16 timer_counter = 0;
        u16 sample_address = 0xC000;
        u16 sample_length = 1;
        u16 current_address = 0xC000;
        u16 bytes_remaining = 0;
        u8 sample_buffer = 0;
        u8 shift = 0;
        u8 bits_remaining = 0;
        u8 output_level = 0;
        u8 rate_index = 0;
        bool buffer_empty = true;
        bool loop = false;
        bool irq_enable = false;
        bool irq_flag = false;
    };

    std::array<PulseChannel, 2> pulse_{};
    TriangleChannel triangle_{};
    NoiseChannel noise_{};
    DmcChannel dmc_{};
    std::array<bool, 4> channel_enabled_{false, false, false, false};

    bool mode5_ = false;
    bool irq_inhibit_ = false;
    bool frame_irq_ = false;
    unsigned frame_cycle_ = 0;
    unsigned pulse_phase_ = 0;

    double music_gain_ = 1.0;
    double effect_gain_ = 1.0;
    std::array<bool, kChannels> channel_effect_{};
    std::array<double, kChannels> channel_gain_{1.0, 1.0, 1.0, 1.0, 1.0};
    using SideGains = std::array<std::array<double, kChannels>, 2>;
    SideGains side_gain_{{{1.0, 1.0, 1.0, 1.0, 1.0}, {1.0, 1.0, 1.0, 1.0, 1.0}}};

    double resample_step_ = kResampleStep;
    double cycles_per_sample_ = 1.0 / kResampleStep;
    double resample_accum_ = 0.0;
    unsigned resample_count_ = 0;
    std::size_t filter_position_ = 0;
    unsigned filter_phase_ = 0;
    // One speaker.  Without stereo, only the first one is used.
    struct Side {
        double resample_sum = 0.0;
        std::array<float, 2 * kFilterTaps> filter_history{};
        double dc_previous_input = 0.0;
        double dc_previous_output = 0.0;
    };
    std::array<Side, 2> side_{};
    unsigned sides_ = 1;
    using Levels = std::array<double, 2>;

    ChannelOptions options_;
    double soft_noise_level_ = 0.0;
    // With no_pops: the volume of the pulses and the noise, a little behind the real one.
    std::array<double, 3> volumes_{};
    bool volumes_move_ = false;
    std::vector<SoundChip*> extra_chips_;
    // The last mix of the console's own channels, and what it was made from
    Levels console_levels_{};
    Levels levels_{};
    std::uint64_t mix_key_ = 0;
    bool mix_known_ = false;

    bool pal_ = false;
    std::function<u8(u16)> prg_reader_;
    std::vector<float> samples_;

    unsigned next_sequencer_cycle() const;
    unsigned cycles_to_next_event() const;
    void skip_quiet_cycles(unsigned cycles);
    void clock_event_cycle();
    void clock_frame_sequencer();
    static const std::array<float, kFilterTaps / 2>& low_pass_filter();
    void accumulate(const Levels& levels, unsigned cycles);
    void filter_samples();
    bool needs_small_steps() const {
        return options_.smooth_triangle || options_.soft_noise || volumes_move_;
    }
    void advance_extras(unsigned cycles);
    void ramp_gains();
    void follow_volumes(unsigned cycles);
    void update_side_gains();
    u16 dmc_rate() const;
    static void advance_pulse(PulseChannel& channel, unsigned clocks);
    bool triangle_moves() const;
    void advance_triangle(unsigned clocks);
    void advance_noise(unsigned clocks);
    void skip_cycles(unsigned cycles);
    void clock_dmc_timer();
    void clock_quarter_frame();
    void clock_half_frame();
    void clock_envelope(PulseChannel& channel);
    void clock_envelope(NoiseChannel& channel);
    void clock_length(PulseChannel& channel);
    void clock_length(NoiseChannel& channel);
    void clock_triangle_length();
    void clock_sweep(PulseChannel& channel, int channel_index);
    int pulse_sweep_target(const PulseChannel& channel, int channel_index) const;
    bool pulse_muted(const PulseChannel& channel, int channel_index) const;
    unsigned pulse_duty(const PulseChannel& channel) const;
    u8 pulse_volume(const PulseChannel& channel, int channel_index) const;
    u8 pulse_output(const PulseChannel& channel, int channel_index) const;
    u8 triangle_output() const;
    u8 noise_volume() const;
    u8 noise_output() const;
    bool dmc_playing() const;
    u8 dmc_output() const;
    double triangle_level(unsigned cycles_later) const;
    double noise_level() const;
    double sharp_noise_level() const;
    // The output during the next cycles, in which nothing happens.
    const Levels& mix_levels(unsigned cycles);
    Levels mix_console(unsigned cycles) const;
    std::uint64_t mix_key() const;
    void fetch_dmc_byte();
    void restart_dmc();
};

} // namespace recca

#endif // RECCA_AUDIO_APU_HPP
