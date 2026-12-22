#include "video/ppu.hpp"
#include "video/renderer.hpp"

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace {

using recca::Framebuffer;
using recca::kChrBytes;
using recca::kPaletteBytes;
using recca::kScreenHeight;
using recca::kScreenWidth;
using recca::VideoEvent;
using recca::VideoFrame;
using recca::VideoState;

int g_failures = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "test_video_renderer: %s\n", message);
        ++g_failures;
    }
}

void check_byte(unsigned actual, unsigned expected, const char* message) {
    if (actual != expected) {
        std::fprintf(stderr, "test_video_renderer: %s: expected 0x%02X, got 0x%02X\n",
                     message, expected, actual);
        ++g_failures;
    }
}

std::array<std::uint8_t, 64> solid_pattern(std::uint8_t color) {
    std::array<std::uint8_t, 64> pattern{};
    pattern.fill(color);
    return pattern;
}

std::array<std::uint8_t, 64> marker_pattern() {
    // Asymmetric 8x8 tile for flip checks.  Most pixels are transparent.
    std::array<std::uint8_t, 64> pattern{};
    pattern[0 * 8 + 0] = 1;
    pattern[1 * 8 + 3] = 3;
    pattern[7 * 8 + 7] = 2;
    return pattern;
}

// Write one 2bpp tile at a physical CHR offset.  With power-on bank registers
// the MMC3 slots map linearly over PPU $0000-$1FFF, so this is also the PPU
// pattern-table address in the tests below.
void put_tile(std::array<std::uint8_t, kChrBytes>& chr,
              unsigned ppu_addr,
              const std::array<std::uint8_t, 64>& pixels) {
    for (unsigned y = 0; y < 8u; ++y) {
        std::uint8_t low = 0;
        std::uint8_t high = 0;
        for (unsigned x = 0; x < 8u; ++x) {
            const unsigned value = pixels[y * 8u + x] & 0x03u;
            const unsigned bit = 7u - x;
            low = static_cast<std::uint8_t>(low | (((value & 1u) != 0u ? 1u : 0u) << bit));
            high = static_cast<std::uint8_t>(high | (((value & 2u) != 0u ? 1u : 0u) << bit));
        }
        chr[ppu_addr + y] = low;
        chr[ppu_addr + 8u + y] = high;
    }
}

void put_gradient_tile(std::array<std::uint8_t, kChrBytes>& chr, unsigned ppu_addr,
                       unsigned shift) {
    std::array<std::uint8_t, 64> pattern{};
    for (unsigned y = 0; y < 8u; ++y) {
        for (unsigned x = 0; x < 8u; ++x) {
            pattern[y * 8u + x] = static_cast<std::uint8_t>(((x + shift) % 3u) + 1u);
        }
    }
    put_tile(chr, ppu_addr, pattern);
}

void set_nametable_tile(VideoState& state, unsigned logical_table, unsigned row,
                        unsigned column, std::uint8_t tile) {
    state.vram[state.map_nametable(logical_table, row * 32u + column)] = tile;
}

void set_attribute(VideoState& state, unsigned logical_table, unsigned offset,
                   std::uint8_t value) {
    state.vram[state.map_nametable(logical_table, 0x03C0u + offset)] = value;
}

void render(const VideoState& state,
            const std::array<std::uint8_t, kChrBytes>& chr,
            Framebuffer& output) {
    VideoFrame frame;
    frame.frame = 0;
    frame.start = state;
    recca::render_frame(frame, chr, output);
}

void render(const VideoFrame& frame,
            const std::array<std::uint8_t, kChrBytes>& chr,
            Framebuffer& output) {
    recca::render_frame(frame, chr, output);
}

std::uint8_t pixel(const Framebuffer& output, unsigned x, unsigned y) {
    return output[y * kScreenWidth + x];
}

void test_state_register_model() {
    VideoState state;
    state.power_on();
    check_byte(state.ppuctrl, 0, "power-on PPUCTRL");
    check_byte(state.mirroring, 0, "power-on mirroring");
    check(state.bank_regs[0] == 0 && state.bank_regs[1] == 2 && state.bank_regs[6] == 0
              && state.bank_regs[7] == 1,
          "power-on MMC3 bank registers");

    // PPUCTRL changes only the nametable bits of t.
    state.t = 0x1234u;
    state.write_ppu(0, 0x01u);
    check_byte(state.ppuctrl, 0x01u, "PPUCTRL write");
    check((state.t & 0x0C00u) == 0x0400u, "PPUCTRL sets t nametable bits");
    check((state.t & 0xF3FFu) == (0x1234u & 0xF3FFu), "PPUCTRL preserves other t bits");

    // PPUSCROLL is latched in two writes; reset_latch restarts the first write.
    state.power_on();
    state.write_ppu(5, 0xFDu); // coarse X = 31, fine X = 5
    check_byte(state.write_toggle, 1, "first PPUSCROLL write sets toggle");
    check_byte(state.fine_x, 5, "PPUSCROLL fine X");
    check_byte(static_cast<unsigned>((state.t & 0x001Fu) | (state.t & 0x0C00u)),
               31u, "PPUSCROLL coarse X");
    state.reset_latch();
    check_byte(state.write_toggle, 0, "reset_latch clears toggle");
    state.write_ppu(5, 0xF8u); // second write would be vertical if not reset
    state.write_ppu(5, 0x00u);
    check_byte(state.fine_x, 0, "first scroll write after reset refreshes fine X");
    check_byte(static_cast<unsigned>(state.t & 0x001Fu), 31u, "first scroll write after reset refreshes coarse X");

    state.power_on();
    state.write_ppu(5, 0x00u);
    state.write_ppu(5, 0xE8u); // coarse Y = 29, fine Y = 0
    check_byte(static_cast<unsigned>((state.t >> 5u) & 0x1Fu), 29u, "second PPUSCROLL write sets coarse Y");
    check_byte(state.write_toggle, 0, "second PPUSCROLL write clears toggle");

    // PPUADDR writes t on the first write and copies t to v on the second.
    state.power_on();
    state.write_ppu(6, 0x27u);
    check_byte(state.write_toggle, 1, "first PPUADDR write sets toggle");
    state.write_ppu(6, 0x60u);
    check(state.v == 0x2760u && state.t == 0x2760u, "second PPUADDR write copies t to v");

    // PPUDATA increments by 1 or 32 and writes through nametable mirroring.
    state.power_on();
    state.write_ppu(0, 0x04u); // increment 32
    state.write_ppu(6, 0x20u);
    state.write_ppu(6, 0x05u);
    state.write_ppu(7, 0xAAu);
    check(state.v == 0x2025u, "PPUDATA+32 advances v");
    state.write_ppu(7, 0xBBu);
    check(state.read_vram(0x2005u) == 0xAAu, "PPUDATA nametable byte 0");
    check(state.read_vram(0x2025u) == 0xBBu, "PPUDATA nametable byte 1");
    check(state.read_vram(0x2805u) == 0xAAu, "vertical mirroring $2000/$2800");
    check(state.read_vram(0x2405u) == 0x00u, "vertical mirroring second table separate");

    // Palette writes mirror $3F10/$14/$18/$1C to $3F00/$04/$08/$0C.
    state.power_on();
    state.write_ppu(6, 0x3Fu);
    state.write_ppu(6, 0x10u);
    state.write_ppu(7, 0x71u);
    check_byte(state.palette[0], 0x31u, "palette write masks to 6 bits and mirrors $3F10");
    check_byte(state.palette_color(0x10u), 0x31u, "palette read mirrors $3F10 to $3F00");
    state.write_ppu(6, 0x3Fu);
    state.write_ppu(6, 0x14u);
    state.write_ppu(7, 0x22u);
    check_byte(state.palette[4], 0x22u, "palette write mirrors $3F14 to $3F04");
    check_byte(state.palette_color(0x14u), 0x22u, "palette read mirrors $3F14 to $3F04");
    state.write_ppu(6, 0x3Fu);
    state.write_ppu(6, 0x04u);
    state.write_ppu(7, 0x0Au);
    check_byte(state.palette_color(0x14u), 0x0Au, "palette mirror uses $3F04 value");

    // OAM address and write wrapping.
    state.power_on();
    state.write_ppu(3, 0xFEu);
    state.write_ppu(4, 0xAAu);
    state.write_ppu(4, 0xBBu);
    check_byte(state.oam[0xFE], 0xAAu, "OAM write at $FE");
    check_byte(state.oam[0xFF], 0xBBu, "OAM write at $FF");
    check_byte(state.oam_addr, 0, "OAM address wraps from $FF to $00");

    // MMC3 register writes used by the renderer.
    state.power_on();
    state.write_mmc3(0x8000u, 0x80u);
    state.write_mmc3(0x8001u, 0x2Au);
    state.write_mmc3(0xA000u, 0x01u);
    check_byte(state.bank_select, 0x80u, "MMC3 bank select");
    check_byte(state.bank_regs[0], 0x2Au, "MMC3 bank data");
    check_byte(state.mirroring, 1, "MMC3 mirroring");
}

void test_nametable_mirroring() {
    VideoState state;
    state.power_on();
    state.mirroring = 0;
    check(state.map_nametable(0, 0x12u) == 0x0012u, "vertical mirroring table 0");
    check(state.map_nametable(2, 0x12u) == 0x0012u, "vertical mirroring table 2 shares 0");
    check(state.map_nametable(1, 0x12u) == 0x0412u, "vertical mirroring table 1");
    check(state.map_nametable(3, 0x12u) == 0x0412u, "vertical mirroring table 3 shares 1");

    state.mirroring = 1;
    check(state.map_nametable(0, 0x34u) == 0x0034u, "horizontal mirroring table 0");
    check(state.map_nametable(1, 0x34u) == 0x0034u, "horizontal mirroring table 1 shares 0");
    check(state.map_nametable(2, 0x34u) == 0x0434u, "horizontal mirroring table 2");
    check(state.map_nametable(3, 0x34u) == 0x0434u, "horizontal mirroring table 3 shares 2");
}

void test_background_tiles_attributes_and_scroll() {
    std::array<std::uint8_t, kChrBytes> chr{};
    put_gradient_tile(chr, 0x0010u, 0); // tile 1
    put_gradient_tile(chr, 0x0020u, 1); // tile 2
    put_gradient_tile(chr, 0x0030u, 2); // tile 3

    VideoState state;
    state.power_on();
    state.palette.fill(0x0Fu);
    state.palette[0] = 0x0Fu;
    state.palette[1] = 0x01u;
    state.palette[2] = 0x02u;
    state.palette[3] = 0x03u;
    state.palette[4] = 0x10u;
    state.palette[5] = 0x11u;
    state.palette[6] = 0x12u;
    state.palette[7] = 0x13u;
    state.ppumask = 0x0Au; // background + left background

    for (unsigned row = 0; row < 4u; ++row) {
        set_nametable_tile(state, 0, row, 0, 1);
        set_nametable_tile(state, 0, row, 1, 2);
        set_nametable_tile(state, 0, row, 2, 3);
        set_nametable_tile(state, 0, row, 3, 0);
    }
    // Top-left 2x2 tiles use background palette 1; top-right uses palette 0.
    set_attribute(state, 0, 0, 0x01u);

    Framebuffer output{};
    render(state, chr, output);
    const std::array<std::uint8_t, 8> tile1 = {1, 2, 3, 1, 2, 3, 1, 2};
    const std::array<std::uint8_t, 8> tile2 = {2, 3, 1, 2, 3, 1, 2, 3};
    const std::array<std::uint8_t, 8> tile3 = {3, 1, 2, 3, 1, 2, 3, 1};
    for (unsigned x = 0; x < 8u; ++x) {
        check_byte(pixel(output, x, 0), state.palette[4u + tile1[x]], "background tile 1 palette 1");
        check_byte(pixel(output, 8u + x, 0), state.palette[4u + tile2[x]], "background tile 2 palette 1");
        check_byte(pixel(output, 16u + x, 0), state.palette[tile3[x]], "background tile 3 palette 0");
    }
    check_byte(pixel(output, 24u, 0), 0x0Fu, "tile 0 uses backdrop");
    check_byte(pixel(output, 8u, 8u), state.palette[4u + tile2[0]], "next tile row repeats attribute palette");

    // Fine X scroll by 5 pixels shifts source columns and crosses into tile 2.
    state.fine_x = 5;
    render(state, chr, output);
    for (unsigned x = 0; x < 16u; ++x) {
        const unsigned world = 5u + x;
        const unsigned column = world / 8u;
        const unsigned source_x = world % 8u;
        std::uint8_t expected = state.palette[0];
        if (column == 0u) {
            const unsigned c = tile1[source_x];
            expected = state.palette[4u + c];
        } else if (column == 1u) {
            const unsigned c = tile2[source_x];
            expected = state.palette[4u + c];
        } else if (column == 2u) {
            const unsigned c = tile3[source_x];
            expected = state.palette[c];
        }
        check_byte(pixel(output, x, 0), expected, "fine X scroll background fetch");
    }

    // Coarse X = 31 with fine X = 0 wraps to the next horizontal nametable.
    state.power_on();
    state.palette.fill(0x0Fu);
    state.palette[1] = 0x01u;
    state.palette[2] = 0x02u;
    state.ppumask = 0x0Au;
    for (unsigned row = 0; row < 30u; ++row) {
        set_nametable_tile(state, 0, row, 31, 1);
        set_nametable_tile(state, 1, row, 0, 2);
    }
    std::array<std::uint8_t, kChrBytes> solid_chr{};
    put_tile(solid_chr, 0x0010u, solid_pattern(1));
    put_tile(solid_chr, 0x0020u, solid_pattern(2));
    state.write_ppu(5, 31u * 8u);
    state.write_ppu(5, 0);
    render(state, solid_chr, output);
    check_byte(pixel(output, 0, 0), 0x01u, "coarse X 31 first tile");
    check_byte(pixel(output, 7, 0), 0x01u, "coarse X 31 end of first tile");
    check_byte(pixel(output, 8, 0), 0x02u, "coarse X wraps to nametable 1");
    check_byte(pixel(output, 15, 0), 0x02u, "nametable 1 tile visible");
}

void test_vertical_increment_and_nametable_toggle() {
    std::array<std::uint8_t, kChrBytes> chr{};
    put_tile(chr, 0x0010u, solid_pattern(1));
    put_tile(chr, 0x0020u, solid_pattern(2));

    VideoState state;
    state.power_on();
    state.mirroring = 1; // horizontal: table 0 at 0, table 2 at $400
    state.palette.fill(0x0Fu);
    state.palette[1] = 0x21u;
    state.palette[2] = 0x22u;
    state.ppumask = 0x0Au;
    set_nametable_tile(state, 0, 29, 0, 1);
    set_nametable_tile(state, 2, 0, 0, 2);
    state.t = 0u; // table 0, coarse X 0, fine Y 0
    state.t = static_cast<std::uint16_t>((state.t & ~0x73E0u) | (29u << 5u));
    Framebuffer output{};
    render(state, chr, output);
    check_byte(pixel(output, 0, 0), 0x21u, "coarse Y 29 row uses table 0");
    check_byte(pixel(output, 0, 7), 0x21u, "coarse Y 29 fine row 7");
    check_byte(pixel(output, 0, 8), 0x22u, "coarse Y 29 wraps to table 2 row 0");
    check_byte(pixel(output, 0, 15), 0x22u, "table 2 row 0 fine row 7");
}

void test_palette_blank_grayscale_and_output_conversion() {
    std::array<std::uint8_t, kChrBytes> chr{};
    put_tile(chr, 0x0010u, solid_pattern(1));
    VideoState state;
    state.power_on();
    state.palette.fill(0u);
    state.palette[0] = 0x27u;
    state.palette[1] = 0x15u;
    state.ppumask = 0u;
    state.t = 0u;
    Framebuffer output{};
    render(state, chr, output);
    check_byte(pixel(output, 0, 0), 0x27u, "rendering off outputs backdrop");
    check_byte(pixel(output, 255, 239), 0x27u, "rendering off outputs backdrop at bottom-right");

    state.ppumask = 0x01u; // grayscale
    render(state, chr, output);
    check_byte(pixel(output, 0, 0), 0x20u, "rendering off grayscale masks backdrop");

    // Background palette hack: when rendering is off and v points into the
    // palette, the addressed palette entry is output.
    state.ppumask = 0u;
    state.palette[5] = 0x09u;
    state.t = 0x3F05u;
    render(state, chr, output);
    check_byte(pixel(output, 0, 0), 0x09u, "rendering off uses palette address in v");

    state.power_on();
    state.palette[0] = 0x0Fu;
    state.palette[1] = 0x25u;
    state.ppumask = 0x0Bu; // background + left background + grayscale
    set_nametable_tile(state, 0, 0, 0, 1);
    render(state, chr, output);
    check_byte(pixel(output, 0, 0), 0x20u, "background grayscale masks output color");

    const auto& palette = recca::default_nes_palette();
    check_byte(static_cast<unsigned>((palette[0x0Fu] >> 16u) & 0xFFu), 0x00u, "default palette index $0F red");
    check_byte(static_cast<unsigned>((palette[0x0Fu] >> 8u) & 0xFFu), 0x00u, "default palette index $0F green");
    check_byte(static_cast<unsigned>(palette[0x0Fu] & 0xFFu), 0x00u, "default palette index $0F blue");
    check_byte(static_cast<unsigned>((palette[0x20u] >> 16u) & 0xFFu), 0xFFu, "default palette index $20 red");
    check_byte(static_cast<unsigned>((palette[0x20u] >> 8u) & 0xFFu), 0xFEu, "default palette index $20 green");
    check_byte(static_cast<unsigned>(palette[0x20u] & 0xFFu), 0xFFu, "default palette index $20 blue");
    check(palette[0x16u] == 0xB53120u, "default palette index $16");
    check(palette[0x17u] == 0x994E00u, "default palette index $17");
    check(palette[0x30u] == 0xFFFEFFu, "default palette index $30");

    Framebuffer fb{};
    fb.fill(0x20u);
    std::array<std::uint8_t, kScreenWidth * kScreenHeight * 3> rgb{};
    recca::framebuffer_to_rgb(fb, rgb);
    check(rgb[0] == 0xFFu && rgb[1] == 0xFEu && rgb[2] == 0xFFu, "framebuffer RGB conversion");
}

void test_chr_bank_mapping_and_raster_split() {
    std::array<std::uint8_t, kChrBytes> chr{};
    put_tile(chr, 0x0010u, solid_pattern(1));
    put_tile(chr, (0x10u << 10u) + 0x0010u, solid_pattern(2));
    put_tile(chr, (0x20u << 10u) + 0x0010u, solid_pattern(3));
    put_tile(chr, (0x30u << 10u) + 0x0010u, solid_pattern(1));

    VideoState state;
    state.power_on();
    state.palette.fill(0x0Fu);
    state.palette[1] = 0x01u;
    state.palette[2] = 0x02u;
    state.palette[3] = 0x03u;
    state.ppumask = 0x0Au;

    for (unsigned row = 0; row < 30u; ++row) {
        for (unsigned column = 0; column < 32u; ++column) {
            set_nametable_tile(state, 0, row, column, 1);
        }
    }
    state.bank_regs[0] = 0x10u; // R0 even -> slot 0 page $10
    Framebuffer output{};

    VideoFrame frame;
    frame.frame = 0;
    frame.start = state;
    frame.events = {
        VideoEvent{VideoEvent::kMapperWrite, 0x8000u, 0x00u, 7},
        VideoEvent{VideoEvent::kMapperWrite, 0x8001u, 0x20u, 7},
    };
    render(frame, chr, output);
    check_byte(pixel(output, 0, 0), 0x02u, "CHR R0 bank before split scanline");
    check_byte(pixel(output, 0, 7), 0x02u, "CHR R0 bank on split scanline");
    check_byte(pixel(output, 0, 8), 0x03u, "CHR R1 bank after split scanline");
    check_byte(pixel(output, 0, 239), 0x03u, "CHR split applies to later scanlines");

    // Bank register bit 0 of R0 is ignored (even/odd pair).
    state.bank_regs[0] = 0x11u;
    state.bank_regs[1] = 0x02u;
    VideoState mode0 = state;
    mode0.bank_select = 0x00u;
    render(mode0, chr, output);
    check_byte(pixel(output, 0, 0), 0x02u, "MMC3 R0 ignores low bit");

    // Mode 1 swaps the 2 KiB halves: background $0000 uses R2, sprite $1000 uses R0.
    state.bank_select = 0x80u;
    state.bank_regs[0] = 0x10u;
    state.bank_regs[2] = 0x30u;
    render(state, chr, output);
    check_byte(pixel(output, 0, 0), 0x01u, "MMC3 mode 1 maps R2 into $0000");
    state.ppuctrl = 0x08u; // 8x8 sprites from $1000
    state.ppumask = 0x14u; // sprites + left sprites, background off
    state.oam.fill(0xFFu);
    state.oam[0] = 9u;
    state.oam[1] = 1u;
    state.oam[2] = 0u;
    state.oam[3] = 20u;
    state.palette[0x12] = 0x32u;
    render(state, chr, output);
    check_byte(pixel(output, 20, 10), 0x32u, "MMC3 mode 1 maps R0 into $1000 sprite table");
}

void test_sprites_8x8_flip_priority_and_limits() {
    std::array<std::uint8_t, kChrBytes> chr{};
    put_tile(chr, 0x1010u, marker_pattern());
    put_tile(chr, 0x1020u, solid_pattern(2));
    put_tile(chr, 0x1030u, solid_pattern(3));

    VideoState state;
    state.power_on();
    state.palette.fill(0x0Fu);
    state.palette[0x11] = 0x31u;
    state.palette[0x12] = 0x32u;
    state.palette[0x13] = 0x33u;
    state.palette[0x15] = 0x35u;
    state.palette[0x16] = 0x36u;
    state.palette[0x17] = 0x37u;
    state.ppuctrl = 0x08u; // 8x8 sprites from $1000
    state.ppumask = 0x14u; // sprites + left sprites
    state.oam.fill(0xFFu);
    // OAM Y=9 displays rows 10..17; X=20.
    state.oam[0] = 9u;
    state.oam[1] = 1u;
    state.oam[2] = 0u;
    state.oam[3] = 20u;
    Framebuffer output{};

    render(state, chr, output);
    check_byte(pixel(output, 20, 10), 0x31u, "sprite unflipped color 1");
    check_byte(pixel(output, 23, 11), 0x33u, "sprite unflipped color 3");
    check_byte(pixel(output, 27, 17), 0x32u, "sprite unflipped color 2");
    check_byte(pixel(output, 21, 10), 0x0Fu, "sprite transparent pixel shows backdrop");
    check_byte(pixel(output, 20, 9), 0x0Fu, "sprite is not drawn one row above Y+1");

    state.oam[2] = 0x40u; // horizontal flip
    render(state, chr, output);
    check_byte(pixel(output, 27, 10), 0x31u, "sprite horizontal flip color 1");
    check_byte(pixel(output, 24, 11), 0x33u, "sprite horizontal flip color 3");
    check_byte(pixel(output, 20, 17), 0x32u, "sprite horizontal flip color 2");

    state.oam[2] = 0x80u; // vertical flip
    render(state, chr, output);
    check_byte(pixel(output, 20, 17), 0x31u, "sprite vertical flip color 1");
    check_byte(pixel(output, 23, 16), 0x33u, "sprite vertical flip color 3");
    check_byte(pixel(output, 27, 10), 0x32u, "sprite vertical flip color 2");

    state.oam[2] = 0xC0u; // both flips
    render(state, chr, output);
    check_byte(pixel(output, 27, 17), 0x31u, "sprite both flips color 1");
    check_byte(pixel(output, 24, 16), 0x33u, "sprite both flips color 3");
    check_byte(pixel(output, 20, 10), 0x32u, "sprite both flips color 2");

    // Sprite palette selection and left-column clipping.
    state.oam[2] = 0x01u; // palette 1
    state.oam[0] = 9u;
    state.oam[1] = 2u; // solid color 2
    state.oam[3] = 4u;
    state.ppumask = 0x10u; // sprites only, left 8 pixels clipped
    render(state, chr, output);
    check_byte(pixel(output, 4, 10), 0x0Fu, "sprite clipped in left 8 columns (x=4)");
    check_byte(pixel(output, 7, 10), 0x0Fu, "sprite clipped in left 8 columns (x=7)");
    check_byte(pixel(output, 8, 10), 0x36u, "sprite visible at x=8 with palette 1");
    check_byte(pixel(output, 11, 10), 0x36u, "sprite visible through x=11");
    state.ppumask = 0x14u;
    render(state, chr, output);
    check_byte(pixel(output, 4, 10), 0x36u, "left sprite column enabled");

    // Overlapping sprites: the first non-transparent OAM pixel wins; a
    // transparent pixel of the first sprite lets the second sprite show.
    state.oam.fill(0xFFu);
    state.oam[0] = 9u;
    state.oam[1] = 1u; // marker, transparent holes
    state.oam[2] = 0u;
    state.oam[3] = 40u;
    state.oam[4] = 9u;
    state.oam[5] = 2u; // solid color 2, palette 1
    state.oam[6] = 0x01u;
    state.oam[7] = 40u;
    render(state, chr, output);
    check_byte(pixel(output, 40, 10), 0x31u, "first OAM sprite priority on opaque pixel");
    check_byte(pixel(output, 41, 10), 0x36u, "transparent first sprite shows second sprite");

    // Background priority: behind-background sprites show only where the
    // background pixel is transparent (tile 0).
    put_tile(chr, 0x0010u, solid_pattern(1));
    put_tile(chr, 0x0020u, solid_pattern(2));
    state = VideoState();
    state.power_on();
    state.palette.fill(0x0Fu);
    state.palette[0] = 0x0Fu;
    state.palette[1] = 0x05u;
    state.palette[0x12] = 0x32u;
    state.ppuctrl = 0x08u;
    state.ppumask = 0x1Eu; // background + sprites + both left masks
    for (unsigned row = 0; row < 30u; ++row) {
        set_nametable_tile(state, 0, row, 1, 1); // column 1 (x=8..15) solid bg
        set_nametable_tile(state, 0, row, 2, 0); // column 2 transparent bg
    }
    state.oam.fill(0xFFu);
    state.oam[0] = 9u;
    state.oam[1] = 2u; // solid color 2
    state.oam[2] = 0x20u; // behind background
    state.oam[3] = 6u; // spans x=6..13: x8..13 overlap solid BG
    render(state, chr, output);
    check_byte(pixel(output, 6, 10), 0x32u, "behind-background sprite over transparent BG");
    check_byte(pixel(output, 8, 10), 0x05u, "behind-background sprite hidden by opaque BG");
    check_byte(pixel(output, 13, 10), 0x05u, "behind-background sprite hidden at BG right edge");
    state.oam[2] = 0x00u; // in front of background
    render(state, chr, output);
    check_byte(pixel(output, 8, 10), 0x32u, "front sprite over opaque BG");

    // Eight sprites per scanline: the ninth OAM entry on a line is hidden.
    state = VideoState();
    state.power_on();
    state.palette.fill(0x0Fu);
    state.palette[0x11] = 0x31u;
    state.ppuctrl = 0x08u;
    state.ppumask = 0x14u;
    state.oam.fill(0xFFu);
    for (unsigned i = 0; i < 9u; ++i) {
        state.oam[i * 4u + 0u] = 9u;
        state.oam[i * 4u + 1u] = 1u;
        state.oam[i * 4u + 2u] = 0u;
        state.oam[i * 4u + 3u] = static_cast<std::uint8_t>(10u + i * 16u);
    }
    render(state, chr, output);
    check_byte(pixel(output, 10, 10), 0x31u, "sprite 0 on scanline visible");
    check_byte(pixel(output, 10 + 7 * 16, 10), 0x31u, "sprite 7 on scanline visible");
    check_byte(pixel(output, 10 + 8 * 16, 10), 0x0Fu, "ninth sprite on scanline hidden");

    // Right-edge clipping does not wrap to the left edge.
    state.oam.fill(0xFFu);
    state.oam[0] = 9u;
    state.oam[1] = 2u;
    state.oam[2] = 0u;
    state.oam[3] = 252u;
    state.palette[0x12] = 0x32u;
    state.ppuctrl = 0x08u;
    state.ppumask = 0x14u;
    render(state, chr, output);
    check_byte(pixel(output, 0, 10), 0x0Fu, "sprite at x=252 does not wrap to x=0");
    check_byte(pixel(output, 255, 10), 0x32u, "sprite at x=252 shows rightmost pixel");
}

void test_sprites_8x16() {
    std::array<std::uint8_t, kChrBytes> chr{};
    std::array<std::uint8_t, 64> top = marker_pattern();
    put_tile(chr, 0x1020u, top); // tile 2 (even, table $1000)
    put_tile(chr, 0x1030u, solid_pattern(3)); // tile 3 (odd, table $1000)
    put_tile(chr, 0x0020u, solid_pattern(2)); // table $0000 tile 2

    VideoState state;
    state.power_on();
    state.palette.fill(0x0Fu);
    state.palette[0x11] = 0x31u;
    state.palette[0x12] = 0x32u;
    state.palette[0x13] = 0x33u;
    state.ppuctrl = 0x20u; // 8x16 sprites; tile byte bit 0 selects table
    state.ppumask = 0x14u;
    state.oam.fill(0xFFu);
    state.oam[0] = 9u; // rows 10..25
    state.oam[1] = 0x03u; // table $1000, tiles 2 and 3
    state.oam[2] = 0u;
    state.oam[3] = 20u;
    Framebuffer output{};

    render(state, chr, output);
    check_byte(pixel(output, 20, 10), 0x31u, "8x16 top tile marker");
    check_byte(pixel(output, 23, 11), 0x33u, "8x16 top tile marker color 3");
    check_byte(pixel(output, 20, 18), 0x33u, "8x16 bottom tile starts at row 8");
    check_byte(pixel(output, 27, 25), 0x33u, "8x16 bottom tile row 7");
    check_byte(pixel(output, 20, 26), 0x0Fu, "8x16 does not draw past 16 rows");

    state.oam[2] = 0x80u; // vertical flip reverses both tiles and their rows
    render(state, chr, output);
    check_byte(pixel(output, 20, 10), 0x33u, "8x16 vertical flip starts with bottom tile");
    check_byte(pixel(output, 20, 25), 0x31u, "8x16 vertical flip ends with top tile marker");

    state.oam[2] = 0x40u; // horizontal flip
    render(state, chr, output);
    check_byte(pixel(output, 27, 10), 0x31u, "8x16 horizontal flip marker");

    state.oam[1] = 0x02u; // bit 0 clear -> table $0000 tile 2/3
    state.oam[2] = 0u;
    render(state, chr, output);
    check_byte(pixel(output, 20, 10), 0x32u, "8x16 chooses table $0000 from tile bit 0");
}

void test_rendering_disabled_scanline_and_dma_events() {
    std::array<std::uint8_t, kChrBytes> chr{};
    put_tile(chr, 0x0010u, solid_pattern(1));
    put_tile(chr, 0x1010u, solid_pattern(2));

    VideoState state;
    state.power_on();
    state.palette.fill(0x0Fu);
    state.palette[0] = 0x0Fu;
    state.palette[1] = 0x21u;
    state.palette[0x12] = 0x32u;
    state.ppuctrl = 0x08u;
    state.ppumask = 0x0Au;
    for (unsigned row = 0; row < 30u; ++row) {
        set_nametable_tile(state, 0, row, 0, 1);
    }
    state.oam.fill(0xFFu);

    VideoFrame frame;
    frame.frame = 0;
    frame.start = state;
    // Palette change at scanline 5 applies from scanline 6 onward; an earlier
    // scanline -1 event applies from the top of the frame.  Each palette upload
    // restores v to the nametable origin with PPUADDR $20:$00.
    frame.events = {
        VideoEvent{VideoEvent::kPpuWrite, 0x2006u, 0x3Fu, -1},
        VideoEvent{VideoEvent::kPpuWrite, 0x2006u, 0x01u, -1},
        VideoEvent{VideoEvent::kPpuWrite, 0x2007u, 0x31u, -1},
        VideoEvent{VideoEvent::kPpuWrite, 0x2006u, 0x20u, -1},
        VideoEvent{VideoEvent::kPpuWrite, 0x2006u, 0x00u, -1},
        VideoEvent{VideoEvent::kPpuWrite, 0x2006u, 0x3Fu, 5},
        VideoEvent{VideoEvent::kPpuWrite, 0x2006u, 0x01u, 5},
        VideoEvent{VideoEvent::kPpuWrite, 0x2007u, 0x11u, 5},
        VideoEvent{VideoEvent::kPpuWrite, 0x2006u, 0x20u, 5},
        VideoEvent{VideoEvent::kPpuWrite, 0x2006u, 0x00u, 5},
    };
    Framebuffer output{};
    render(frame, chr, output);
    check_byte(pixel(output, 1, 0), 0x31u, "scanline -1 palette event applies at row 0");
    check_byte(pixel(output, 1, 5), 0x31u, "scanline 5 event not yet applied at row 5");
    check_byte(pixel(output, 1, 6), 0x11u, "scanline 5 event applies at row 6");
    check_byte(pixel(output, 1, 239), 0x11u, "scanline 5 event persists");

    state.ppumask = 0x14u; // sprites only
    frame.start = state;
    frame.events.clear();
    frame.events = {
        VideoEvent{VideoEvent::kOamByte, 0u, 4u, 4},
        VideoEvent{VideoEvent::kOamByte, 1u, 1u, 4},
        VideoEvent{VideoEvent::kOamByte, 2u, 0u, 4},
        VideoEvent{VideoEvent::kOamByte, 3u, 30u, 4},
    };
    render(frame, chr, output);
    check_byte(pixel(output, 30, 4), 0x0Fu, "OAM event not applied before its scanline");
    check_byte(pixel(output, 30, 5), 0x32u, "OAM event applies on following scanline");

    // A frame event can disable rendering on a lower split line.
    state.ppumask = 0x0Au;
    state.palette[0] = 0x07u;
    state.palette[1] = 0x21u;
    frame.start = state;
    frame.events = {
        VideoEvent{VideoEvent::kPpuWrite, 0x2001u, 0x00u, 99},
    };
    render(frame, chr, output);
    check_byte(pixel(output, 1, 99), 0x21u, "background renders before disabled split");
    check_byte(pixel(output, 1, 100), 0x07u, "disabled split outputs backdrop");
}

void test_raster_scroll_split() {
    std::array<std::uint8_t, kChrBytes> chr{};
    put_tile(chr, 0x0010u, solid_pattern(1));
    put_tile(chr, 0x0020u, solid_pattern(2));

    VideoState state;
    state.power_on();
    state.palette.fill(0x0Fu);
    state.palette[0] = 0x0Fu;
    state.palette[1] = 0x01u;
    state.palette[2] = 0x02u;
    state.ppumask = 0x0Au;
    state.ppuctrl = 0x00u;
    state.t = 0u;
    state.v = 0u;
    for (unsigned row = 0; row < 30u; ++row) {
        for (unsigned column = 0; column < 32u; ++column) {
            set_nametable_tile(state, 0, row, column, 1);
            set_nametable_tile(state, 1, row, column, 1);
        }
    }
    for (unsigned row = 27u; row < 30u; ++row) {
        for (unsigned column = 0; column < 32u; ++column) {
            set_nametable_tile(state, 1, row, column, 2);
        }
    }

    VideoFrame frame;
    frame.frame = 0;
    frame.start = state;
    // Gameplay-style split at scanline 10: PPUCTRL selects NT1 in t, PPUADDR
    // $27:$60 sets v to NT1 row 27 fine Y 2, then PPUSCROLL 0,0 leaves t
    // horizontal at NT1/column 0 so the status rows keep using NT1.
    frame.events = {
        VideoEvent{VideoEvent::kPpuWrite, 0x2000u, 0x01u, 10},
        VideoEvent{VideoEvent::kPpuWrite, 0x2006u, 0x27u, 10},
        VideoEvent{VideoEvent::kPpuWrite, 0x2006u, 0x60u, 10},
        VideoEvent{VideoEvent::kPpuWrite, 0x2005u, 0x00u, 10},
        VideoEvent{VideoEvent::kPpuWrite, 0x2005u, 0x00u, 10},
    };
    Framebuffer output{};
    render(frame, chr, output);
    check_byte(pixel(output, 0, 0), 0x01u, "pre-split scanline uses playfield nametable");
    check_byte(pixel(output, 0, 10), 0x01u, "split scanline itself is still playfield");
    check_byte(pixel(output, 0, 11), 0x02u, "split scanline + 1 uses NT1 row 27");
    check_byte(pixel(output, 0, 18), 0x02u, "status split continues through NT1 row 27");
    check_byte(pixel(output, 0, 19), 0x02u, "status split advances to NT1 row 28");
    check_byte(pixel(output, 0, 32), 0x02u, "status split advances through NT1 row 29");
    check_byte(pixel(output, 0, 33), 0x01u, "status split wraps to NT1 row 0");
    check_byte(pixel(output, 0, 239), 0x01u, "status split keeps using NT1");

    // A scroll split written with PPUSCROLL modifies t; the renderer copies
    // t horizontal bits at the end of each rendered scanline.
    state.t = 0u;
    state.v = 0u;
    for (unsigned row = 0; row < 30u; ++row) {
        for (unsigned column = 0; column < 32u; ++column) {
            set_nametable_tile(state, 0, row, column, 1);
            set_nametable_tile(state, 1, row, column, 2);
        }
    }
    frame.start = state;
    frame.events = {
        VideoEvent{VideoEvent::kPpuWrite, 0x2000u, 0x01u, 20},
        VideoEvent{VideoEvent::kPpuWrite, 0x2005u, 0x00u, 20},
        VideoEvent{VideoEvent::kPpuWrite, 0x2005u, 0x00u, 20},
    };
    render(frame, chr, output);
    check_byte(pixel(output, 0, 21), 0x01u, "scroll write applies after horizontal copy");
    check_byte(pixel(output, 0, 22), 0x02u, "scroll write takes effect on following scanline");
}

} // namespace

int main() {
    test_state_register_model();
    test_nametable_mirroring();
    test_background_tiles_attributes_and_scroll();
    test_vertical_increment_and_nametable_toggle();
    test_palette_blank_grayscale_and_output_conversion();
    test_chr_bank_mapping_and_raster_split();
    test_sprites_8x8_flip_priority_and_limits();
    test_sprites_8x16();
    test_rendering_disabled_scanline_and_dma_events();
    test_raster_scroll_split();
    if (g_failures != 0) {
        std::fprintf(stderr, "test_video_renderer: %d failure(s)\n", g_failures);
        return 1;
    }
    std::printf("test_video_renderer: OK\n");
    return 0;
}
