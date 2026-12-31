#include "audio/apu.hpp"
#include "audio/nsf.hpp"
#include "audio/sound_stage.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <utility>
#include <vector>

namespace {

int failures = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "test_apu: %s\n", message);
        ++failures;
    }
}

double rising_crossing_frequency(const std::vector<float>& samples) {
    double mean = 0.0;
    for (float value : samples) {
        mean += static_cast<double>(value);
    }
    mean /= static_cast<double>(samples.size());
    bool negative = false;
    unsigned crossings = 0;
    for (float value : samples) {
        const double x = static_cast<double>(value) - mean;
        if (x < -0.005) {
            negative = true;
        } else if (x > 0.005) {
            if (negative) {
                ++crossings;
            }
            negative = false;
        }
    }
    const double seconds = static_cast<double>(samples.size())
        / static_cast<double>(recca::Apu::kSampleRate);
    return static_cast<double>(crossings) / seconds;
}

double peak_amplitude(const std::vector<float>& samples) {
    double peak = 0.0;
    for (float value : samples) {
        peak = std::max(peak, std::fabs(static_cast<double>(value)));
    }
    return peak;
}

bool close_ratio(double actual, double expected, double tolerance) {
    return std::fabs(actual - expected) <= expected * tolerance;
}

// Pass over the moment after power-on and the 5 ms in which the gains change.
void settle(recca::Apu& apu) {
    apu.clock_cpu(180000u);
    (void)apu.take_samples();
}

void test_pulse() {
    recca::Apu apu;
    apu.write(0x4015u, 0x00u);
    apu.write(0x4000u, 0xBFu); // duty 2, halt, constant volume 15
    apu.write(0x4001u, 0x00u); // sweep off
    apu.write(0x4002u, 100u);
    apu.write(0x4015u, 0x01u);
    apu.write(0x4003u, 0x08u); // timer high 0, length index 1
    settle(apu);
    apu.clock_cpu(178977u);
    const std::vector<float> samples = apu.take_samples();
    check(samples.size() >= 4795u && samples.size() <= 4805u,
          "pulse rate is 48 kHz");
    check(peak_amplitude(samples) > 0.05, "pulse output is audible");
    const double frequency = rising_crossing_frequency(samples);
    const double expected = 1789773.0 / (16.0 * 101.0);
    check(close_ratio(frequency, expected, 0.06),
          "pulse frequency matches timer period");
}

void test_triangle() {
    recca::Apu apu;
    apu.write(0x4015u, 0x04u);
    apu.write(0x4008u, 0xFFu); // control + reload 127
    apu.write(0x400Au, 100u);
    apu.write(0x400Bu, 0x08u);
    settle(apu);
    apu.clock_cpu(178977u);
    const std::vector<float> samples = apu.take_samples();
    check(peak_amplitude(samples) > 0.05, "triangle output is audible");
    const double frequency = rising_crossing_frequency(samples);
    const double expected = 1789773.0 / (32.0 * 101.0);
    check(close_ratio(frequency, expected, 0.06),
          "triangle frequency matches timer period");
}

void test_noise() {
    recca::Apu apu;
    apu.write(0x4015u, 0x08u);
    apu.write(0x400Cu, 0x3Fu); // constant volume 15
    apu.write(0x400Eu, 0x0Fu); // period 4068
    apu.write(0x400Fu, 0x08u);
    apu.clock_cpu(178977u);
    const std::vector<float> samples = apu.take_samples();
    check(peak_amplitude(samples) > 0.01, "noise output is audible");
    bool varies = false;
    for (std::size_t i = 1; i < samples.size(); ++i) {
        if (std::fabs(samples[i] - samples[i - 1]) > 0.001f) {
            varies = true;
            break;
        }
    }
    check(varies, "noise output changes over time");
    apu.write(0x4015u, 0x00u);
    apu.clock_cpu(20000u);
    (void)apu.take_samples();
    apu.clock_cpu(20000u);
    const std::vector<float> muted = apu.take_samples();
    check(peak_amplitude(muted) < 0.01, "disabled noise is silent");
}

double largest_step(const std::vector<float>& samples) {
    double largest = 0.0;
    for (std::size_t i = 1; i < samples.size(); ++i) {
        largest = std::max(largest,
                           std::fabs(static_cast<double>(samples[i]) - samples[i - 1]));
    }
    return largest;
}

// Stopping a channel must hold its level: a jump to zero is an audible click.
void test_stopped_channels_do_not_click() {
    recca::Apu dmc;
    dmc.write(0x4011u, 0x7Fu);
    dmc.write(0x4015u, 0x10u);
    dmc.write(0x4015u, 0x10u);
    dmc.clock_cpu(400000u);
    (void)dmc.take_samples();
    dmc.write(0x4015u, 0x00u);
    dmc.clock_cpu(20000u);
    check(largest_step(dmc.take_samples()) < 0.02, "stopping the DMC does not click");

    recca::Apu triangle;
    triangle.write(0x4015u, 0x04u);
    triangle.write(0x4008u, 0xFFu);
    triangle.write(0x400Au, 0xFFu);
    triangle.write(0x400Bu, 0x09u);
    settle(triangle);
    for (unsigned i = 0; i < 40u; ++i) {
        triangle.clock_cpu(8000u + i * 531u); // stop and restart at varied phases
        triangle.write(0x4015u, 0x00u);
        triangle.clock_cpu(3000u);
        triangle.write(0x4015u, 0x04u);
        triangle.write(0x400Bu, 0x09u);
    }
    check(largest_step(triangle.take_samples()) < 0.02,
          "stopping and restarting the triangle does not click");
}

void test_dmc() {
    recca::Apu apu;
    std::vector<recca::u16> reads;
    apu.set_prg_reader([&reads](recca::u16 address) {
        reads.push_back(address);
        return static_cast<recca::u8>(0xFFu);
    });
    apu.write(0x4010u, 0x0Fu); // no loop, no IRQ, rate 54
    apu.write(0x4011u, 0x00u);
    apu.write(0x4012u, 0x00u); // $C000
    apu.write(0x4013u, 0x01u); // 17 bytes
    apu.write(0x4015u, 0x10u);
    check((apu.read_status() & 0x10u) != 0u, "DMC active after the start");
    apu.clock_cpu(10000u);
    check(reads.size() == 17u && reads[0] == 0xC000u, "DMC reads sample at $C000");
    const std::vector<float> samples = apu.take_samples();
    check(peak_amplitude(samples) > 0.005, "DMC output is audible");
    check((apu.read_status() & 0x10u) == 0u, "DMC inactive after the sample");

    recca::Apu looping;
    unsigned fetches = 0;
    looping.set_prg_reader([&fetches](recca::u16) -> recca::u8 {
        ++fetches;
        return 0xAAu;
    });
    looping.write(0x4010u, 0x4Fu); // loop, rate 54
    looping.write(0x4012u, 0x00u);
    looping.write(0x4013u, 0x00u);
    looping.write(0x4015u, 0x10u);
    looping.clock_cpu(1000u);
    check(fetches >= 2u, "looping DMC restarts its sample");

    recca::Apu irq_apu;
    irq_apu.set_prg_reader([](recca::u16) -> recca::u8 { return 0x00u; });
    irq_apu.write(0x4010u, 0x8Fu); // IRQ enable, rate 54
    irq_apu.write(0x4012u, 0x00u);
    irq_apu.write(0x4013u, 0x00u);
    irq_apu.write(0x4015u, 0x10u);
    irq_apu.clock_cpu(200u);
    check((irq_apu.read_status() & 0x80u) != 0u, "DMC IRQ flag sets");
    check((irq_apu.read_status() & 0x80u) == 0u, "status read clears DMC IRQ");
}

void test_length_and_frame_irq() {
    recca::Apu apu;
    apu.write(0x4015u, 0x01u);
    apu.write(0x4000u, 0x1Fu); // duty 0, loop off, constant 15
    apu.write(0x4003u, 0x18u); // length index 3 -> 2
    check((apu.read_status() & 0x01u) != 0u, "length counter starts set");
    apu.clock_cpu(31000u);
    check((apu.read_status() & 0x01u) == 0u, "length counter expires and silences");

    recca::Apu frame;
    frame.write(0x4017u, 0x00u);
    frame.clock_cpu(29829u);
    check((frame.read_status() & 0x40u) != 0u, "4-step frame IRQ sets");
    check((frame.read_status() & 0x40u) == 0u, "status read clears frame IRQ");

    recca::Apu inhibited;
    inhibited.write(0x4017u, 0x40u);
    inhibited.clock_cpu(40000u);
    check((inhibited.read_status() & 0x40u) == 0u,
          "$4017 bit 6 inhibits frame IRQ");
}

// Music and sound-effect channels have separate gains.
void test_gains() {
    const auto pulse = [](double music, double effects, bool effect) {
        recca::Apu apu;
        apu.set_channel_effect(0, effect);
        apu.set_gains(music, effects);
        apu.write(0x4000u, 0xBFu);
        apu.write(0x4001u, 0x00u);
        apu.write(0x4002u, 100u);
        apu.write(0x4015u, 0x01u);
        apu.write(0x4003u, 0x08u);
        settle(apu);
        apu.clock_cpu(89488u);
        return apu.take_samples();
    };
    check(pulse(1.0, 0.0, false) == pulse(1.0, 1.0, true), "full gain changes nothing");
    check(peak_amplitude(pulse(0.0, 1.0, false)) < 0.001, "muted music");
    check(peak_amplitude(pulse(1.0, 0.0, true)) < 0.001, "muted effects");
    const double half = peak_amplitude(pulse(0.5, 1.0, false));
    check(half > 0.0 && half < peak_amplitude(pulse(1.0, 1.0, false)), "quieter music");
}

void test_resample_and_status() {
    recca::Apu apu;
    apu.write(0x4015u, 0x0Fu);
    apu.clock_cpu(178977u);
    const std::vector<float> samples = apu.take_samples();
    check(samples.size() >= 4795u && samples.size() <= 4805u,
          "resampler produces 48 kHz from CPU cycles");
    check(apu.take_samples().empty(), "take_samples clears buffered samples");

    recca::Apu status;
    status.write(0x4015u, 0x00u);
    check((status.read_status() & 0x0Fu) == 0u, "disabled channels report zero");
}

using Writes = std::vector<std::pair<recca::u16, recca::u8>>;

// Half a second of an NSF file whose init makes these writes.  play is its other routine.
std::vector<float> play_writes(unsigned chips, const Writes& writes,
                               const std::vector<recca::u8>& play_code = {0x60u}, bool pal = false) {
    std::vector<recca::u8> file(recca::NsfHeader::kSize, 0u);
    const recca::u8 magic[] = {'N', 'E', 'S', 'M', 0x1Au, 1u};
    std::copy(std::begin(magic), std::end(magic), file.begin());
    file[0x06] = file[0x07] = 1u;
    file[0x09] = 0x80u;                 // load $8000
    file[0x0B] = 0x80u;                 // init $8000
    file[0x7A] = pal ? 1u : 0u;
    file[0x7B] = static_cast<recca::u8>(chips);
    for (const auto& write : writes) {  // LDA #value; STA address
        file.insert(file.end(), {0xA9u, write.second, 0x8Du,
                                 static_cast<recca::u8>(write.first),
                                 static_cast<recca::u8>(write.first >> 8u)});
    }
    file.push_back(0x60u); // RTS
    const std::size_t play = 0x8000u + file.size() - recca::NsfHeader::kSize;
    file[0x0C] = static_cast<recca::u8>(play);
    file[0x0D] = static_cast<recca::u8>(play >> 8u);
    file.insert(file.end(), play_code.begin(), play_code.end());
    const auto player = recca::NsfPlayer::create(file, 1);
    std::vector<float> stereo(2u * 48000u);
    if (player == nullptr) {
        return stereo;
    }
    (void)player->render(stereo.data(), stereo.size() / 2u);
    std::vector<float> mono;
    for (std::size_t frame = 24000u; frame < 48000u; ++frame) {
        mono.push_back(stereo[2u * frame]);
    }
    return mono;
}

double height(const std::vector<float>& samples) {
    const auto range = std::minmax_element(samples.begin(), samples.end());
    return static_cast<double>(*range.second) - static_cast<double>(*range.first);
}

// The same note on every chip, compared with a pulse channel of the console.
void test_sound_chips() {
    const double pulse = height(play_writes(0u, {{0x4015u, 1u}, {0x4000u, 0xBFu},
                                                  {0x4001u, 8u}, {0x4002u, 253u},
                                                  {0x4003u, 0u}}));
    Writes namco{{0xF800u, 0x80u}};
    for (unsigned i = 0; i < 0x80u; ++i) { // a square wave of 16 steps at the start
        namco.push_back({0x4800u, i < 4u ? 0xFFu : 0x00u});
    }
    for (const auto& entry : Writes{{0x78u, 0x1Bu}, {0x7Au, 0x0Fu}, {0x7Cu, 0xF0u},
                                    {0x7Eu, 0x00u}, {0x7Fu, 0x0Fu}}) {
        namco.push_back({0xF800u, static_cast<recca::u8>(entry.first)});
        namco.push_back({0x4800u, entry.second});
    }
    Writes fm; // the instrument of a tune: a carrier alone, without an envelope
    for (const auto& entry : Writes{{0x00u, 0x21u}, {0x01u, 0x21u}, {0x02u, 0x3Fu}, {0x03u, 0x00u},
                                    {0x04u, 0xF0u}, {0x05u, 0xF0u}, {0x06u, 0x0Fu}, {0x07u, 0x0Fu},
                                    {0x10u, 0x22u}, {0x30u, 0x00u}, {0x20u, 0x19u}}) {
        fm.push_back({0x9010u, static_cast<recca::u8>(entry.first)});
        fm.push_back({0x9030u, entry.second});
    }
    Writes disk{{0x4089u, 0x80u}};
    for (unsigned i = 0; i < 64u; ++i) {
        disk.push_back({static_cast<recca::u16>(0x4040u + i), i < 32u ? 63u : 0u});
    }
    disk.insert(disk.end(), {{0x4089u, 0u}, {0x4080u, 0xA0u}, {0x4082u, 0x07u},
                             {0x4083u, 0x04u}});
    struct Case {
        const char* name;
        unsigned chip;
        Writes writes;
        double quietest; // times the height of the pulse
        double loudest;
    };
    const Case cases[] = {
        {"VRC6 pulse", recca::kChipVrc6,
         {{0x9000u, 0x7Fu}, {0x9001u, 253u}, {0x9002u, 0x80u}}, 0.9, 1.1},
        {"VRC6 saw", recca::kChipVrc6,
         {{0xB000u, 42u}, {0xB001u, 0x21u}, {0xB002u, 0x81u}}, 1.4, 2.4},
        {"MMC5", recca::kChipMmc5,
         {{0x5015u, 1u}, {0x5000u, 0xBFu}, {0x5002u, 253u}, {0x5003u, 0u}}, 0.9, 1.1},
        {"Namco 163", recca::kChipNamco163, namco, 3.0, 4.0},
        {"Sunsoft 5B", recca::kChipSunsoft5B,
         {{0xC000u, 7u}, {0xE000u, 0x3Eu}, {0xC000u, 0u}, {0xE000u, 127u}, {0xC000u, 8u},
          {0xE000u, 12u}}, 0.75, 1.0},
        {"Disk System", recca::kChipDiskSystem, disk, 1.9, 2.9},
        {"VRC7", recca::kChipVrc7, fm, 2.4, 3.6},
    };
    for (const Case& test : cases) {
        const std::vector<float> samples = play_writes(test.chip, test.writes);
        const double pitch = rising_crossing_frequency(samples);
        const double loudness = height(samples) / pulse;
        std::printf("%s: %.0f Hz, %.2f times a pulse\n", test.name, pitch, loudness);
        check(close_ratio(pitch, 440.0, 0.02), test.name);
        check(loudness > test.quietest && loudness < test.loudest, test.name);
        check(peak_amplitude(play_writes(0u, test.writes)) < 0.01,
              "silent when the file does not ask for the chip");
    }
}

// Tunes that play samples by themselves need the right time, also in a play routine that
// takes longer than the time between two calls.
void test_nsf_timing() {
    // Two loops: LDA #127; STA $4011; LDY #200; DEY; BNE; LDA #0; STA $4011; LDY #200;
    // DEY; BNE; JMP.  Together 2017 cycles
    const std::vector<recca::u8> wave{0xA9u, 0x7Fu, 0x8Du, 0x11u, 0x40u, 0xA0u, 200u, 0x88u, 0xD0u, 0xFDu,
                                      0xA9u, 0x00u, 0x8Du, 0x11u, 0x40u, 0xA0u, 200u, 0x88u, 0xD0u, 0xFDu,
                                      0x4Cu, 0x01u, 0x80u};
    const std::vector<float> samples = play_writes(0u, {}, wave);
    const double pitch = rising_crossing_frequency(samples);
    std::printf("samples in a long play routine: %.0f Hz\n", pitch);
    check(close_ratio(pitch, 1789773.0 / 2017.0, 0.005), "a play routine without an end goes on");
    // The European console is slower, so the same period is a lower note.
    const Writes note{{0x4015u, 1u}, {0x4000u, 0xBFu}, {0x4001u, 8u}, {0x4002u, 253u}, {0x4003u, 0u}};
    check(close_ratio(rising_crossing_frequency(play_writes(0u, note, {0x60u}, true)),
                      1662607.0 / (16.0 * 254.0), 0.02), "files for the European console");
}

// Channels that cannot be heard are skipped, and still have to be where they would be.
void test_silent_channels() {
    const auto play = [](unsigned step) {
        recca::Apu apu;
        apu.write(0x4015u, 0x0Fu);
        apu.write(0x4001u, 0x08u);
        apu.write(0x4002u, 100u);
        apu.write(0x4000u, 0xB0u); // no volume yet
        apu.write(0x4003u, 0x08u);
        apu.write(0x400Au, 0u); // a triangle at the highest pitch
        apu.write(0x400Eu, 3u);
        for (unsigned cycles = 0; cycles < 60000u; cycles += step) {
            apu.clock_cpu(step);
        }
        apu.write(0x4000u, 0xBFu);
        apu.write(0x400Cu, 0x3Fu);
        apu.write(0x400Fu, 0x08u);
        (void)apu.take_samples();
        for (unsigned cycles = 0; cycles < 60000u; cycles += step) {
            apu.clock_cpu(step);
        }
        return apu.take_samples();
    };
    const std::vector<float> whole = play(60000u);
    const std::vector<float> steps = play(1u);
    float difference = whole.size() == steps.size() ? 0.0f : 1.0f;
    for (std::size_t i = 0; i < whole.size() && i < steps.size(); ++i) {
        difference = std::max(difference, std::fabs(whole[i] - steps[i]));
    }
    check(difference < 1e-5f && height(whole) > 0.05, "skipped cycles sound like single ones");
}

// Pulse 1 on one side and pulse 2 on the other; without options nothing changes.
void test_channel_options() {
    const auto play = [](const recca::ChannelOptions& options) {
        recca::Apu apu;
        apu.set_channel_options(options);
        apu.write(0x4015u, 0x05u);
        apu.write(0x4000u, 0xBFu);
        apu.write(0x4001u, 0x08u);
        apu.write(0x4002u, 253u);
        apu.write(0x4003u, 0x08u);
        apu.write(0x4008u, 0xFFu);
        apu.write(0x400Au, 126u);
        apu.write(0x400Bu, 0x08u);
        apu.clock_cpu(180000u);
        (void)apu.take_samples();
        apu.clock_cpu(180000u);
        std::vector<float> stereo = apu.take_stereo();
        std::array<std::vector<float>, 2> sides;
        for (std::size_t i = 0; i < stereo.size(); ++i) {
            sides[i % 2u].push_back(stereo[i]);
        }
        return sides;
    };
    const auto original = play({});
    check(original[0] == original[1] && height(original[0]) > 0.05, "mono by default");
    recca::ChannelOptions options;
    options.stereo = recca::StereoMix::kWide;
    const auto wide = play(options);
    check(height(wide[0]) > 0.05 && height(wide[1]) < 0.001, "WIDE has both of these left");
    options.stereo = recca::StereoMix::kPins;
    const auto pins = play(options);
    check(height(pins[0]) > 0.05 && height(pins[1]) > 0.05 && pins[0] != pins[1],
          "PINS has pulses left and the triangle right");
    recca::ChannelOptions smooth;
    smooth.smooth_triangle = true;
    const auto smoothed = play(smooth);
    check(close_ratio(height(smoothed[0]), height(original[0]), 0.1)
              && smoothed[0] != original[0], "a smooth triangle is as loud");

    // The start and the end of a note must not move the middle of the wave.
    const auto jump = [](bool no_pops) {
        recca::Apu apu;
        recca::ChannelOptions still;
        still.no_pops = no_pops;
        apu.set_channel_options(still);
        apu.write(0x4015u, 0x01u);
        apu.write(0x4001u, 0x08u);
        apu.write(0x4002u, 100u);
        apu.write(0x4000u, 0xB0u); // duty 2, volume 0
        apu.write(0x4003u, 0u);
        apu.clock_cpu(1789773u);
        (void)apu.take_samples();
        apu.write(0x4000u, 0xBFu); // volume 15
        apu.clock_cpu(29780u);
        double sum = 0.0;
        const std::vector<float> samples = apu.take_samples();
        for (const float sample : samples) {
            sum += static_cast<double>(sample);
        }
        return std::fabs(sum / static_cast<double>(samples.size()));
    };
    check(jump(true) < 0.1 * jump(false), "no jump when a note starts");

    // Nor may the volume jump in the middle of a wave.
    const auto step = [](bool no_pops) {
        recca::Apu apu;
        recca::ChannelOptions still;
        still.no_pops = no_pops;
        apu.set_channel_options(still);
        apu.write(0x4015u, 0x01u);
        apu.write(0x4001u, 0x08u);
        apu.write(0x4002u, 0xFFu); // 55 Hz, 436 samples for each half
        apu.write(0x4000u, 0xBFu);
        apu.write(0x4003u, 0x07u);
        apu.clock_cpu(1789773u / 55u + 4000u); // away from both edges
        (void)apu.take_samples();
        apu.write(0x4000u, 0xB3u); // volume 3
        apu.clock_cpu(3000u);
        const std::vector<float> samples = apu.take_samples();
        float largest = 0.0f;
        for (std::size_t i = 1; i < samples.size(); ++i) {
            largest = std::max(largest, std::fabs(samples[i] - samples[i - 1u]));
        }
        return largest;
    };
    check(step(true) < 0.25f * step(false), "no jump when the volume changes");
}

void test_sound_stage() {
    std::vector<float> tone;
    for (int i = 0; i < 48000; ++i) { // 60 Hz
        const float value = 0.3f * std::sin(static_cast<float>(i) * 0.00785398f);
        tone.push_back(value);
        tone.push_back(value);
    }
    const auto loudness = [&](const recca::StageOptions& options) {
        recca::SoundStage stage;
        std::vector<float> samples = tone;
        stage.process(samples, options);
        return height(std::vector<float>(samples.end() - 9600, samples.end()));
    };
    std::vector<float> untouched = tone;
    recca::SoundStage().process(untouched, {});
    check(untouched == tone, "the default changes nothing");
    check(loudness({recca::OutputStage::kNes, 0, 0}) < 0.4, "an NES has less bass");
    check(loudness({recca::OutputStage::kFamicom, 0, 0}) > 0.45, "a Famicom has more of it");
    check(loudness({recca::OutputStage::kClean, 3, 0}) > 0.8, "bass boost");
    recca::SoundStage stage;
    std::vector<float> click(96000u, 0.0f);
    click[0] = click[1] = 1.0f;
    stage.process(click, {recca::OutputStage::kClean, 0, 3});
    check(height(std::vector<float>(click.begin() + 9600, click.begin() + 19200)) > 0.01
              && height(std::vector<float>(click.end() - 9600, click.end())) < 0.01,
          "a room sounds on and then gets quiet");
}

} // namespace

int main() {
    test_pulse();
    test_triangle();
    test_noise();
    test_dmc();
    test_stopped_channels_do_not_click();
    test_length_and_frame_irq();
    test_resample_and_status();
    test_gains();
    test_sound_chips();
    test_nsf_timing();
    test_silent_channels();
    test_channel_options();
    test_sound_stage();
    if (failures != 0) {
        std::fprintf(stderr, "test_apu: %d failure(s)\n", failures);
        return 1;
    }
    std::printf("test_apu: OK\n");
    return 0;
}
