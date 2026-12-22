#ifndef RECCA_VIDEO_PPU_HPP
#define RECCA_VIDEO_PPU_HPP

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace recca {

constexpr unsigned kScreenWidth = 256;
constexpr unsigned kScreenHeight = 240;
constexpr std::size_t kNametableBytes = 0x0800;
constexpr std::size_t kPaletteBytes = 0x20;
constexpr std::size_t kOamBytes = 0x100;
constexpr std::size_t kChrBytes = 0x20000;

// One render-visible CPU write, stamped with the emulated scanline at which
// it happened.  Events are replayed on the frame-start snapshot while drawing
// scanlines, so raster-split register writes take effect on the following line.
struct VideoEvent {
    enum Kind : std::uint8_t {
        kPpuWrite = 0,
        kMapperWrite = 1,
        kOamByte = 2,
    };

    std::uint8_t kind = kPpuWrite;
    std::uint16_t addr = 0;
    std::uint8_t value = 0;
    std::int16_t scanline = -1;
};

// PPU-visible state needed by the nametable/OAM/palette renderer.  This is
// separate from Machine's P2 status/vblank stub so lockstep output stays
// unchanged.
struct VideoState {
    std::uint8_t ppuctrl = 0;
    std::uint8_t ppumask = 0;
    std::uint16_t t = 0;
    std::uint16_t v = 0;
    std::uint8_t fine_x = 0;
    std::uint8_t write_toggle = 0;
    std::uint8_t oam_addr = 0;
    std::uint8_t mirroring = 0;
    std::uint8_t bank_select = 0;
    std::array<std::uint8_t, 8> bank_regs{0, 2, 4, 5, 6, 7, 0, 1};
    std::array<std::uint8_t, kNametableBytes> vram{};
    std::array<std::uint8_t, kPaletteBytes> palette{};
    std::array<std::uint8_t, kOamBytes> oam{};

    void power_on();
    void reset_latch();
    void write_ppu(unsigned reg, std::uint8_t value);
    void write_mmc3(std::uint16_t addr, std::uint8_t value);
    void write_oam_byte(std::uint8_t index, std::uint8_t value);

    // Map a logical nametable (0=$2000, 1=$2400, 2=$2800, 3=$2C00) and an
    // offset within the 1 KiB table to physical 2 KiB VRAM.
    unsigned map_nametable(unsigned logical_table, unsigned offset) const;
    std::uint8_t read_nametable(unsigned logical_table, unsigned offset) const;
    // Read a byte through the PPU $2000-$3EFF window (mirrors included).
    std::uint8_t read_vram(std::uint16_t ppu_addr) const;

    static unsigned palette_index(unsigned index);
    std::uint8_t palette_color(unsigned index) const;
};

struct VideoFrame {
    std::uint32_t frame = 0;
    VideoState start;
    std::vector<VideoEvent> events;
};

} // namespace recca

#endif // RECCA_VIDEO_PPU_HPP
