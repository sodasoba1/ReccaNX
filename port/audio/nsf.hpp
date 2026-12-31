#ifndef RECCA_AUDIO_NSF_HPP
#define RECCA_AUDIO_NSF_HPP

#include "audio/apu.hpp"
#include "audio/cpu6502.hpp"
#include "audio/music_stream.hpp"
#include "audio/sound_chips.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace recca {

// The fixed first part of an NSF file: music ripped from an NES game.
struct NsfHeader {
    static constexpr std::size_t kSize = 0x80;

    int songs = 0;
    int first_song = 1;
    std::uint16_t load = 0;
    std::uint16_t init = 0;
    std::uint16_t play = 0;
    double play_seconds = 0.0; // between two calls of play
    std::array<std::uint8_t, 8> banks{};
    bool banked = false;
    bool pal = false; // only for the European console, which is slower
    std::uint8_t extra_chips = 0; // SoundChipBit

    // False when data is not an NSF file.
    static bool parse(const std::uint8_t* data, std::size_t size, NsfHeader& header);
};

// Plays one song of an NSF file on a 6502 interpreter and an Apu of its own.
class NsfPlayer : public MusicStream, private CpuBus {
public:
    // song counts from 1.  Returns nullptr when file is not a usable NSF.
    static std::unique_ptr<NsfPlayer> create(const std::vector<std::uint8_t>& file, int song);

    bool render(float* samples, std::size_t frames) override;
    void set_channel_options(const ChannelOptions& options) override;

private:
    NsfHeader header_;
    Apu apu_;
    Cpu6502 cpu_{*this};
    std::array<std::uint8_t, 0x0800> ram_{};
    std::array<std::uint8_t, 0x2000> work_ram_{}; // $6000-$7FFF
    std::vector<std::uint8_t> rom_;               // whole 4 KiB banks
    // Offsets in rom_ for $6000, $7000 ... $F000.  The first two are only for files that
    // use the Disk System, where $6000-$DFFF is memory that can be written.
    std::array<std::size_t, 10> bank_{};
    std::array<std::uint8_t, 0x0400> chip_ram_{}; // $5C00-$5FFF of the MMC5
    std::array<std::uint8_t, 2> factors_{};       // of the MMC5's multiplier
    std::vector<std::unique_ptr<SoundChip>> chips_;
    double cycles_due_ = 0.0;
    unsigned silent_cycles_ = 0; // not yet passed on to apu_
    unsigned stolen_cycles_ = 0; // by the sample channel, from the CPU
    bool blank_ = false;         // the picture of a console would be over
    bool endless_init_ = false;  // play interrupts it, then
    bool in_interrupt_ = false;
    Cpu6502::Registers interrupted_{};
    std::vector<float> ready_;
    std::size_t ready_used_ = 0;

    NsfPlayer() = default;
    std::uint8_t read(std::uint16_t addr) override;
    void write(std::uint16_t addr, std::uint8_t value) override;
    bool uses(SoundChipBit chip) const { return (header_.extra_chips & chip) != 0u; }
    void catch_up();
    void select_bank(std::size_t slot, std::uint8_t bank);
    void start(int song);
    unsigned step_cpu();
    void run_init(unsigned max_cycles);
    void play_once();
};

} // namespace recca

#endif // RECCA_AUDIO_NSF_HPP
