#ifndef RECCA_AUDIO_SOUND_CHIPS_HPP
#define RECCA_AUDIO_SOUND_CHIPS_HPP

#include <cstdint>
#include <memory>
#include <vector>

namespace recca {

// A sound chip that some Famicom cartridges and the Disk System added to the five
// channels of the console.  Time is counted in cycles of the console's CPU.
class SoundChip {
public:
    virtual ~SoundChip() = default;

    // Every write from $4020 up; a chip ignores addresses that are not its own.
    virtual void write(std::uint16_t addr, std::uint8_t value) = 0;
    // False when nothing of this chip is at the address.
    virtual bool read(std::uint16_t addr, std::uint8_t& value);

    // Cycles until the output can change next, at least 1.
    virtual unsigned cycles_to_next_event() const = 0;
    // Move on, never past the next event.
    virtual void advance(unsigned cycles) = 0;
    // On the scale of the console's own mix, where one pulse channel at full volume
    // is 0.149.
    virtual double level() const = 0;
};

// The bits of byte $7B in an NSF file.
enum SoundChipBit : unsigned {
    kChipVrc6 = 0x01u,
    kChipVrc7 = 0x02u,
    kChipDiskSystem = 0x04u,
    kChipMmc5 = 0x08u,
    kChipNamco163 = 0x10u,
    kChipSunsoft5B = 0x20u,
};

// The VRC7 is missing, so its channels stay silent.
std::vector<std::unique_ptr<SoundChip>> make_sound_chips(unsigned bits);

} // namespace recca

#endif // RECCA_AUDIO_SOUND_CHIPS_HPP
