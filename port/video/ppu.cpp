#include "video/ppu.hpp"

namespace recca {

void VideoState::power_on() {
    ppuctrl = 0;
    ppumask = 0;
    t = 0;
    v = 0;
    fine_x = 0;
    write_toggle = 0;
    oam_addr = 0;
    mirroring = 0;
    bank_select = 0;
    bank_regs = {0, 2, 4, 5, 6, 7, 0, 1};
    vram.fill(0);
    palette.fill(0);
    oam.fill(0);
}

void VideoState::reset_latch() {
    write_toggle = 0;
}

unsigned VideoState::palette_index(unsigned index) {
    index &= 0x1Fu;
    if ((index & 0x13u) == 0x10u) {
        index &= ~0x10u;
    }
    return index;
}

std::uint8_t VideoState::palette_color(unsigned index) const {
    return static_cast<std::uint8_t>(palette[palette_index(index)] & 0x3Fu);
}

void VideoState::write_oam_byte(std::uint8_t index, std::uint8_t value) {
    oam[index] = value;
}

void VideoState::write_mmc3(std::uint16_t addr, std::uint8_t value) {
    switch (static_cast<unsigned>(addr) & 0xE001u) {
    case 0x8000u:
        bank_select = value;
        break;
    case 0x8001u:
        bank_regs[bank_select & 0x07u] = value;
        break;
    case 0xA000u:
        mirroring = static_cast<std::uint8_t>(value & 0x01u);
        break;
    default:
        break;
    }
}

void VideoState::write_ppu(unsigned reg, std::uint8_t value) {
    switch (reg & 0x07u) {
    case 0u:
        ppuctrl = value;
        t = static_cast<std::uint16_t>((t & ~0x0C00u) | ((static_cast<unsigned>(value) & 0x03u) << 10u));
        break;
    case 1u:
        ppumask = value;
        break;
    case 2u:
        // Writes to PPUSTATUS are ignored; only reads reset the latch.
        break;
    case 3u:
        oam_addr = value;
        break;
    case 4u:
        oam[oam_addr] = value;
        oam_addr = static_cast<std::uint8_t>(oam_addr + 1u);
        break;
    case 5u:
        if (write_toggle == 0) {
            t = static_cast<std::uint16_t>((t & ~0x001Fu) | (static_cast<unsigned>(value) >> 3u));
            fine_x = static_cast<std::uint8_t>(value & 0x07u);
            write_toggle = 1;
        } else {
            t = static_cast<std::uint16_t>((t & ~0x73E0u)
                | ((static_cast<unsigned>(value) & 0xF8u) << 2u)
                | ((static_cast<unsigned>(value) & 0x07u) << 12u));
            write_toggle = 0;
        }
        break;
    case 6u:
        if (write_toggle == 0) {
            t = static_cast<std::uint16_t>((t & 0x00FFu)
                | ((static_cast<unsigned>(value) & 0x3Fu) << 8u));
            write_toggle = 1;
        } else {
            t = static_cast<std::uint16_t>((t & 0xFF00u) | value);
            v = t;
            write_toggle = 0;
        }
        break;
    case 7u: {
        const unsigned address = static_cast<unsigned>(v) & 0x3FFFu;
        if (address >= 0x3F00u) {
            palette[palette_index(address & 0x1Fu)] = static_cast<std::uint8_t>(value & 0x3Fu);
        } else if (address >= 0x2000u) {
            const unsigned logical = (address >> 10u) & 0x03u;
            const unsigned offset = address & 0x03FFu;
            vram[map_nametable(logical, offset)] = value;
        }
        const unsigned increment = (ppuctrl & 0x04u) != 0u ? 32u : 1u;
        v = static_cast<std::uint16_t>((v + increment) & 0x7FFFu);
        break;
    }
    default:
        break;
    }
}

unsigned VideoState::map_nametable(unsigned logical_table, unsigned offset) const {
    unsigned base = 0;
    if (mirroring == 0) {
        // Vertical mirroring: $2000/$2800 share the first 1 KiB.
        base = (logical_table & 0x01u) != 0u ? 0x0400u : 0u;
    } else {
        // Horizontal mirroring: $2000/$2400 share the first 1 KiB.
        base = (logical_table & 0x02u) != 0u ? 0x0400u : 0u;
    }
    return base + (offset & 0x03FFu);
}

std::uint8_t VideoState::read_nametable(unsigned logical_table, unsigned offset) const {
    return vram[map_nametable(logical_table, offset)];
}

std::uint8_t VideoState::read_vram(std::uint16_t ppu_addr) const {
    const unsigned address = static_cast<unsigned>(ppu_addr) & 0x3FFFu;
    if (address >= 0x3F00u) {
        return palette_color(address & 0x1Fu);
    }
    if (address >= 0x2000u) {
        const unsigned logical = (address >> 10u) & 0x03u;
        return vram[map_nametable(logical, address & 0x03FFu)];
    }
    return 0;
}

} // namespace recca
