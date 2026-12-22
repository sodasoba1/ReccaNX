#include "video/renderer.hpp"

#include <algorithm>
#include <array>
#include <cstring>

namespace recca {

namespace {

void increment_vertical(std::uint16_t& v) {
    if ((v & 0x7000u) != 0x7000u) {
        v = static_cast<std::uint16_t>(v + 0x1000u);
        return;
    }
    v = static_cast<std::uint16_t>(v & ~0x7000u);
    unsigned coarse_y = (static_cast<unsigned>(v) & 0x03E0u) >> 5u;
    if (coarse_y == 29u) {
        coarse_y = 0;
        v = static_cast<std::uint16_t>(v ^ 0x0800u);
    } else if (coarse_y == 31u) {
        coarse_y = 0;
    } else {
        ++coarse_y;
    }
    v = static_cast<std::uint16_t>((static_cast<unsigned>(v) & ~0x03E0u) | (coarse_y << 5u));
}

std::array<unsigned, 8> chr_pages(const VideoState& state) {
    const unsigned r0 = static_cast<unsigned>(state.bank_regs[0]) & 0xFEu;
    const unsigned r1 = static_cast<unsigned>(state.bank_regs[1]) & 0xFEu;
    const unsigned r2 = static_cast<unsigned>(state.bank_regs[2]) & 0x7Fu;
    const unsigned r3 = static_cast<unsigned>(state.bank_regs[3]) & 0x7Fu;
    const unsigned r4 = static_cast<unsigned>(state.bank_regs[4]) & 0x7Fu;
    const unsigned r5 = static_cast<unsigned>(state.bank_regs[5]) & 0x7Fu;
    if ((state.bank_select & 0x80u) == 0u) {
        return {r0, (r0 + 1u) & 0x7Fu, r1, (r1 + 1u) & 0x7Fu, r2, r3, r4, r5};
    }
    return {r2, r3, r4, r5, r0, (r0 + 1u) & 0x7Fu, r1, (r1 + 1u) & 0x7Fu};
}

// The eight 2-bit pixels of a pattern row, leftmost pixel in the low byte.
using PatternRow = std::uint64_t;

constexpr std::array<PatternRow, 256> make_plane_table() {
    std::array<PatternRow, 256> table{};
    for (unsigned bits = 0; bits < 256u; ++bits) {
        PatternRow row = 0;
        for (unsigned x = 0; x < 8u; ++x) {
            row |= static_cast<PatternRow>((bits >> (7u - x)) & 1u) << (x * 8u);
        }
        table[bits] = row;
    }
    return table;
}

constexpr std::array<PatternRow, 256> kPlane = make_plane_table();

PatternRow read_pattern_row(const std::array<std::uint8_t, kChrBytes>& chr_rom,
                            const std::array<unsigned, 8>& pages,
                            unsigned ppu_addr) {
    const unsigned page = pages[(ppu_addr >> 10u) & 0x07u] & 0x7Fu;
    const std::uint8_t* row = &chr_rom[(page << 10u) + (ppu_addr & 0x03FFu)];
    return kPlane[row[0]] | (kPlane[row[8]] << 1u);
}

std::uint8_t blank_color(const VideoState& state) {
    const unsigned address = static_cast<unsigned>(state.v) & 0x3FFFu;
    if (address >= 0x3F00u) {
        return state.palette_color(address & 0x1Fu);
    }
    return state.palette_color(0);
}

void render_scanline(const VideoState& state,
                     const std::array<std::uint8_t, kChrBytes>& chr_rom,
                     unsigned y,
                     Framebuffer* output,
                     FrameLayers* layers, // filled in place of output if set
                     unsigned max_sprites_per_line,
                     const ColorSwap& swap) {
    const std::array<unsigned, 8> pages = chr_pages(state);
    const bool bg_enabled = (state.ppumask & 0x08u) != 0u;
    const bool sprites_enabled = (state.ppumask & 0x10u) != 0u;
    const bool rendering = bg_enabled || sprites_enabled;
    const unsigned row_offset = y * kScreenWidth;

    if (!rendering) {
        const std::uint8_t color = static_cast<std::uint8_t>(swap_hue(blank_color(state), swap.background)
            & ((state.ppumask & 0x01u) != 0u ? 0x30u : 0x3Fu));
        if (layers != nullptr) {
            std::fill_n(&layers->background[row_offset], kScreenWidth,
                        static_cast<std::uint8_t>(color | FrameLayers::kFlag));
            std::fill_n(&layers->sprites[row_offset], kScreenWidth, FrameLayers::kNoSprite);
        } else {
            std::fill_n(&(*output)[row_offset], kScreenWidth, color);
        }
        return;
    }

    const unsigned fine_y = (static_cast<unsigned>(state.v) >> 12u) & 0x07u;
    const unsigned coarse_y = (static_cast<unsigned>(state.v) >> 5u) & 0x1Fu;
    const unsigned coarse_x = static_cast<unsigned>(state.v) & 0x1Fu;
    const unsigned base_nt_x = (static_cast<unsigned>(state.v) >> 10u) & 0x01u;
    const unsigned base_nt_y = (static_cast<unsigned>(state.v) >> 11u) & 0x01u;
    const unsigned base_table = base_nt_x | (base_nt_y << 1u);
    const unsigned bg_table = (state.ppuctrl & 0x10u) != 0u ? 0x1000u : 0x0000u;

    const std::uint8_t color_mask = (state.ppumask & 0x01u) != 0u ? 0x30u : 0x3Fu;
    std::array<std::uint8_t, 32> colors{};
    for (unsigned index = 0; index < colors.size(); ++index) {
        const int steps = index < 16u ? swap.background : swap.sprites;
        colors[index] = static_cast<std::uint8_t>(
            swap_hue(state.palette_color(index), steps) & color_mask);
    }

    // Palette index per pixel; 0 is transparent.  One tile of slack on the
    // right takes the partly scrolled-in 33rd tile and clipped sprites.
    std::array<std::uint8_t, kScreenWidth + 8u> background{};
    if (bg_enabled) {
        std::array<std::uint8_t, kScreenWidth + 16u> tiles;
        for (unsigned tile_x = 0; tile_x <= kScreenWidth / 8u; ++tile_x) {
            const unsigned tile_column = coarse_x + tile_x;
            const unsigned column = tile_column & 0x1Fu;
            const unsigned table = base_table ^ (tile_column >> 5u);
            const std::uint8_t tile = state.read_nametable(table, (coarse_y << 5u) + column);
            const std::uint8_t attribute = state.read_nametable(
                table, 0x03C0u + (coarse_y >> 2u) * 8u + (column >> 2u));
            const unsigned quadrant = ((coarse_y & 2u) << 1u) | (column & 2u);
            const std::uint8_t palette = static_cast<std::uint8_t>(
                ((attribute >> quadrant) & 0x03u) * 4u);
            const PatternRow row = read_pattern_row(chr_rom, pages,
                bg_table + static_cast<unsigned>(tile) * 16u + fine_y);
            for (unsigned x = 0; x < 8u; ++x) {
                const std::uint8_t value = static_cast<std::uint8_t>((row >> (x * 8u)) & 3u);
                tiles[tile_x * 8u + x] = value != 0u
                    ? static_cast<std::uint8_t>(palette + value) : std::uint8_t{0};
            }
        }
        std::copy_n(tiles.begin() + state.fine_x, kScreenWidth, background.begin());
        if ((state.ppumask & 0x02u) == 0u) {
            std::fill_n(background.begin(), 8u, std::uint8_t{0});
        }
    }

    // Palette index in the low bits, kBehind for sprites behind the background.
    constexpr std::uint8_t kBehind = 0x80u;
    std::array<std::uint8_t, kScreenWidth + 8u> sprites{};
    bool any_sprite = false;
    if (sprites_enabled) {
        const unsigned height = (state.ppuctrl & 0x20u) != 0u ? 16u : 8u;
        unsigned sprite_count = 0;
        for (unsigned index = 0; index < 64u && sprite_count < max_sprites_per_line; ++index) {
            const unsigned base = index * 4u;
            const unsigned sprite_y = state.oam[base] + 1u;
            if (y < sprite_y || y >= sprite_y + height) {
                continue;
            }
            ++sprite_count;
            const unsigned tile = state.oam[base + 1u];
            const unsigned attributes = state.oam[base + 2u];
            const unsigned sprite_x = state.oam[base + 3u];
            unsigned row = y - sprite_y;
            if ((attributes & 0x80u) != 0u) {
                row = height - 1u - row;
            }
            unsigned pattern_address = 0;
            if (height == 16u) {
                const unsigned table = (tile & 0x01u) != 0u ? 0x1000u : 0x0000u;
                const unsigned tile_index = (tile & 0xFEu) + (row >= 8u ? 1u : 0u);
                pattern_address = table + tile_index * 16u + (row & 0x07u);
            } else {
                const unsigned table = (state.ppuctrl & 0x08u) != 0u ? 0x1000u : 0x0000u;
                pattern_address = table + tile * 16u + row;
            }
            const PatternRow pixels = read_pattern_row(chr_rom, pages, pattern_address);
            if (pixels == 0u) {
                continue;
            }
            any_sprite = true;
            const std::uint8_t flags = static_cast<std::uint8_t>(
                0x10u + (attributes & 0x03u) * 4u
                + ((attributes & 0x20u) != 0u ? kBehind : 0u));
            const bool flip = (attributes & 0x40u) != 0u;
            for (unsigned column = 0; column < 8u; ++column) {
                const unsigned source = flip ? 7u - column : column;
                const std::uint8_t value =
                    static_cast<std::uint8_t>((pixels >> (source * 8u)) & 3u);
                std::uint8_t& target = sprites[sprite_x + column];
                if (value != 0u && target == 0u) {
                    target = static_cast<std::uint8_t>(flags + value);
                }
            }
        }
        if ((state.ppumask & 0x04u) == 0u) {
            std::fill_n(sprites.begin(), 8u, std::uint8_t{0});
        }
    }

    if (layers != nullptr) {
        for (unsigned x = 0; x < kScreenWidth; ++x) {
            const std::uint8_t back = background[x];
            const std::uint8_t sprite = sprites[x];
            layers->background[row_offset + x] = static_cast<std::uint8_t>(
                colors[back] | (back == 0u ? FrameLayers::kFlag : 0u));
            layers->sprites[row_offset + x] = sprite == 0u ? FrameLayers::kNoSprite
                : static_cast<std::uint8_t>(
                      colors[sprite & 0x1Fu]
                      | ((sprite & kBehind) != 0u ? FrameLayers::kFlag : 0u));
        }
        return;
    }
    std::uint8_t* out = &(*output)[row_offset];
    if (!any_sprite) {
        for (unsigned x = 0; x < kScreenWidth; ++x) {
            out[x] = colors[background[x]];
        }
        return;
    }
    for (unsigned x = 0; x < kScreenWidth; ++x) {
        const std::uint8_t sprite = sprites[x];
        const bool show = sprite != 0u && ((sprite & kBehind) == 0u || background[x] == 0u);
        out[x] = colors[show ? (sprite & 0x1Fu) : background[x]];
    }
}

void apply_event(VideoState& state, const VideoEvent& event) {
    switch (event.kind) {
    case VideoEvent::kPpuWrite:
        state.write_ppu(event.addr & 0x07u, event.value);
        break;
    case VideoEvent::kMapperWrite:
        state.write_mmc3(event.addr, event.value);
        break;
    case VideoEvent::kOamByte:
        state.write_oam_byte(static_cast<std::uint8_t>(event.addr & 0xFFu), event.value);
        break;
    default:
        break;
    }
}

void render_lines(const VideoFrame& frame, const std::array<std::uint8_t, kChrBytes>& chr_rom,
                  Framebuffer* output, FrameLayers* layers, unsigned max_sprites_per_line,
                  const ColorSwap& swap) {
    VideoState state = frame.start;
    state.v = state.t;
    std::size_t next_event = 0;

    for (unsigned y = 0; y < kScreenHeight; ++y) {
        while (next_event < frame.events.size()
               && frame.events[next_event].scanline < static_cast<std::int16_t>(y)) {
            apply_event(state, frame.events[next_event]);
            ++next_event;
        }
        render_scanline(state, chr_rom, y, output, layers, max_sprites_per_line, swap);
        const bool rendering = (state.ppumask & 0x18u) != 0u;
        if (rendering) {
            state.v = static_cast<std::uint16_t>((state.v & ~0x041Fu) | (state.t & 0x041Fu));
            increment_vertical(state.v);
        }
    }
}

} // namespace

void render_frame_with_sprite_limit(const VideoFrame& frame,
                                    const std::array<std::uint8_t, kChrBytes>& chr_rom,
                                    Framebuffer& output,
                                    unsigned max_sprites_per_line,
                                    const ColorSwap& swap) {
    render_lines(frame, chr_rom, &output, nullptr, max_sprites_per_line, swap);
}

void render_frame_layers(const VideoFrame& frame,
                         const std::array<std::uint8_t, kChrBytes>& chr_rom,
                         FrameLayers& output,
                         unsigned max_sprites_per_line,
                         const ColorSwap& swap) {
    render_lines(frame, chr_rom, nullptr, &output, max_sprites_per_line, swap);
}

void render_frame(const VideoFrame& frame,
                  const std::array<std::uint8_t, kChrBytes>& chr_rom,
                  Framebuffer& output) {
    render_frame_with_sprite_limit(frame, chr_rom, output, 8u);
}

void framebuffer_to_rgb(const Framebuffer& framebuffer,
                        std::array<std::uint8_t, kScreenWidth * kScreenHeight * 3>& rgb) {
    const auto& palette = default_nes_palette();
    for (std::size_t i = 0; i < framebuffer.size(); ++i) {
        const std::uint32_t color = palette[framebuffer[i] & 0x3Fu];
        rgb[i * 3u + 0u] = static_cast<std::uint8_t>((color >> 16u) & 0xFFu);
        rgb[i * 3u + 1u] = static_cast<std::uint8_t>((color >> 8u) & 0xFFu);
        rgb[i * 3u + 2u] = static_cast<std::uint8_t>(color & 0xFFu);
    }
}

void colors_to_rgba(const std::uint8_t* colors, std::size_t count, const Palette& palette,
                    std::uint8_t* rgba) {
    std::array<std::uint32_t, 64> lookup{};
    for (std::size_t i = 0; i < lookup.size(); ++i) {
        const std::uint8_t bytes[4] = {
            static_cast<std::uint8_t>((palette[i] >> 16u) & 0xFFu),
            static_cast<std::uint8_t>((palette[i] >> 8u) & 0xFFu),
            static_cast<std::uint8_t>(palette[i] & 0xFFu), 255u};
        std::memcpy(&lookup[i], bytes, sizeof(bytes));
    }
    for (std::size_t i = 0; i < count; ++i) {
        std::memcpy(rgba + i * 4u, &lookup[colors[i] & 0x3Fu], 4u);
    }
}

void framebuffer_to_rgba(const Framebuffer& framebuffer, const Palette& palette,
                         std::uint8_t* rgba) {
    colors_to_rgba(framebuffer.data(), framebuffer.size(), palette, rgba);
}

} // namespace recca
