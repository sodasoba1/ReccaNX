#include "video/enhanced.hpp"

#include <algorithm>
#include <array>
#include <memory>
#include <vector>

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

std::uint8_t read_chr(const std::array<std::uint8_t, kChrBytes>& chr_rom,
                      const std::array<unsigned, 8>& pages,
                      unsigned ppu_addr) {
    const unsigned slot = (ppu_addr >> 10u) & 0x07u;
    const unsigned offset = ppu_addr & 0x03FFu;
    const unsigned page = pages[slot] & 0x7Fu;
    return chr_rom[(page << 10u) + offset];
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

void palette_rgb(const VideoState& state, const EnhanceOptions& options,
                 unsigned palette_index, bool grayscale, std::uint8_t* dst) {
    unsigned color = swap_hue(state.palette_color(palette_index),
                              palette_index < 16u ? options.swap.background
                                                  : options.swap.sprites);
    if (grayscale) {
        color &= 0x30u;
    }
    const std::uint32_t rgb = options.palette[color & 0x3Fu];
    dst[0] = static_cast<std::uint8_t>((rgb >> 16u) & 0xFFu);
    dst[1] = static_cast<std::uint8_t>((rgb >> 8u) & 0xFFu);
    dst[2] = static_cast<std::uint8_t>(rgb & 0xFFu);
    dst[3] = 255u;
}

void set_pixel(Image& image, int x, int y, const std::uint8_t* rgba) {
    std::uint8_t* dst = image.pixel(x, y);
    dst[0] = rgba[0];
    dst[1] = rgba[1];
    dst[2] = rgba[2];
    dst[3] = 255u;
}

struct SpriteInfo {
    unsigned index = 0;
};

void render_hd_frame(const VideoFrame& frame,
                     const std::array<std::uint8_t, kChrBytes>& chr_rom,
                     const EnhanceOptions& options,
                     Image& output) {
    const HdPack& pack = *options.hd_pack;
    const int scale = pack.scale > 0 ? pack.scale : 1;
    const int out_w = static_cast<int>(kScreenWidth) * scale;
    const int out_h = static_cast<int>(kScreenHeight) * scale;
    output = Image(out_w, out_h);

    VideoState state = frame.start;
    state.v = state.t;
    std::size_t next_event = 0;
    const unsigned max_sprites = options.no_flicker ? 64u : 8u;

    std::vector<std::uint8_t> bg_pixels(static_cast<std::size_t>(out_w) * 4u);
    std::vector<std::uint8_t> bg_opaque(static_cast<std::size_t>(out_w));
    std::vector<std::uint8_t> spr_pixels(static_cast<std::size_t>(out_w) * 4u);
    std::vector<std::uint8_t> spr_opaque(static_cast<std::size_t>(out_w));
    std::vector<std::uint8_t> spr_behind(static_cast<std::size_t>(out_w));

    for (unsigned y = 0; y < kScreenHeight; ++y) {
        while (next_event < frame.events.size()
               && frame.events[next_event].scanline < static_cast<std::int16_t>(y)) {
            apply_event(state, frame.events[next_event]);
            ++next_event;
        }
        const bool rendering = (state.ppumask & 0x18u) != 0u;
        const bool bg_enabled = (state.ppumask & 0x08u) != 0u;
        const bool sprites_enabled = (state.ppumask & 0x10u) != 0u;
        const bool grayscale = (state.ppumask & 0x01u) != 0u;
        const std::array<unsigned, 8> pages = chr_pages(state);
        const unsigned fine_y = (static_cast<unsigned>(state.v) >> 12u) & 0x07u;
        const unsigned coarse_y = (static_cast<unsigned>(state.v) >> 5u) & 0x1Fu;
        const unsigned coarse_x = static_cast<unsigned>(state.v) & 0x1Fu;
        const unsigned base_nt_x = (static_cast<unsigned>(state.v) >> 10u) & 0x01u;
        const unsigned base_nt_y = (static_cast<unsigned>(state.v) >> 11u) & 0x01u;
        const unsigned base_table = base_nt_x | (base_nt_y << 1u);
        const unsigned bg_table = (state.ppuctrl & 0x10u) != 0u ? 0x1000u : 0x0000u;
        std::uint8_t backdrop[4];
        palette_rgb(state, options, 0u, grayscale, backdrop);

        for (int sy = 0; sy < scale; ++sy) {
            // Background pass.
            for (unsigned x = 0; x < kScreenWidth; ++x) {
                if (!bg_enabled) {
                    for (int sx = 0; sx < scale; ++sx) {
                        const int hx = static_cast<int>(x) * scale + sx;
                        std::copy(backdrop, backdrop + 4, &bg_pixels[static_cast<std::size_t>(hx) * 4u]);
                        bg_opaque[static_cast<std::size_t>(hx)] = 0;
                    }
                    continue;
                }
                if (x < 8u && (state.ppumask & 0x02u) == 0u) {
                    for (int sx = 0; sx < scale; ++sx) {
                        const int hx = static_cast<int>(x) * scale + sx;
                        std::copy(backdrop, backdrop + 4, &bg_pixels[static_cast<std::size_t>(hx) * 4u]);
                        bg_opaque[static_cast<std::size_t>(hx)] = 0;
                    }
                    continue;
                }
                const unsigned world_x = coarse_x * 8u + state.fine_x + x;
                const unsigned tile_column = world_x >> 3u;
                const unsigned carry = tile_column >> 5u;
                const unsigned column = tile_column & 0x1Fu;
                const unsigned table = base_table ^ carry;
                const unsigned nametable_offset = (coarse_y << 5u) + column;
                const unsigned attribute_offset = 0x03C0u + (coarse_y >> 2u) * 8u + (column >> 2u);
                const std::uint8_t tile = state.read_nametable(table, nametable_offset);
                const std::uint8_t attribute = state.read_nametable(table, attribute_offset);
                const unsigned quadrant = ((coarse_y & 2u) << 1u) | (column & 2u);
                const unsigned palette_number = (attribute >> quadrant) & 0x03u;
                const unsigned pattern_address = bg_table + static_cast<unsigned>(tile) * 16u + fine_y;
                const std::uint8_t low = read_chr(chr_rom, pages, pattern_address);
                const std::uint8_t high = read_chr(chr_rom, pages, pattern_address + 8u);
                const unsigned source_column = world_x & 0x07u;
                const unsigned bit = 7u - source_column;
                const unsigned color = ((low >> bit) & 0x01u) | (((high >> bit) & 0x01u) << 1u);
                const unsigned chr_page = pages[(pattern_address >> 10u) & 7u] & 0x7Fu;
                const unsigned page_tile = (pattern_address & 0x03FFu) >> 4u;
                const Image* replacement = pack.find(HdTileKind::kBackground, chr_page,
                                                     page_tile, palette_number);
                std::uint8_t native_pixel[4];
                if (color == 0u) {
                    std::copy(backdrop, backdrop + 4, native_pixel);
                } else {
                    palette_rgb(state, options, palette_number * 4u + color, grayscale,
                                native_pixel);
                }
                for (int sx = 0; sx < scale; ++sx) {
                    const int hx = static_cast<int>(x) * scale + sx;
                    std::uint8_t* dst = &bg_pixels[static_cast<std::size_t>(hx) * 4u];
                    bool opaque = color != 0u;
                    if (replacement != nullptr) {
                        const int image_x = static_cast<int>(source_column) * scale + sx;
                        const int image_y = static_cast<int>(fine_y) * scale + sy;
                        const std::uint8_t* src = replacement->pixel(image_x, image_y);
                        if (src[3] >= 128u) {
                            dst[0] = src[0];
                            dst[1] = src[1];
                            dst[2] = src[2];
                            dst[3] = 255u;
                            opaque = true;
                        } else {
                            std::copy(native_pixel, native_pixel + 4, dst);
                        }
                    } else {
                        std::copy(native_pixel, native_pixel + 4, dst);
                    }
                    bg_opaque[static_cast<std::size_t>(hx)] = opaque ? 1u : 0u;
                }
            }

            // Sprite pass.
            std::fill(spr_opaque.begin(), spr_opaque.end(), 0u);
            std::fill(spr_behind.begin(), spr_behind.end(), 0u);
            if (sprites_enabled) {
                const unsigned height = (state.ppuctrl & 0x20u) != 0u ? 16u : 8u;
                unsigned sprite_count = 0;
                for (unsigned index = 0; index < 64u && sprite_count < max_sprites; ++index) {
                    const unsigned base = index * 4u;
                    const unsigned sprite_y = state.oam[base] + 1u;
                    if (y < sprite_y || y >= sprite_y + height) {
                        continue;
                    }
                    ++sprite_count;
                    const unsigned tile = state.oam[base + 1u];
                    const unsigned attributes = state.oam[base + 2u];
                    const unsigned sprite_x = state.oam[base + 3u];
                    const bool hflip = (attributes & 0x40u) != 0u;
                    const bool vflip = (attributes & 0x80u) != 0u;
                    const bool behind = (attributes & 0x20u) != 0u;
                    unsigned row = y - sprite_y;
                    if (vflip) {
                        row = height - 1u - row;
                    }
                    unsigned pattern_address = 0;
                    unsigned tile_row = 0;
                    if (height == 16u) {
                        const unsigned table = (tile & 0x01u) != 0u ? 0x1000u : 0x0000u;
                        const unsigned tile_index = (tile & 0xFEu) + (row >= 8u ? 1u : 0u);
                        tile_row = row & 0x07u;
                        pattern_address = table + tile_index * 16u + tile_row;
                    } else {
                        const unsigned table = (state.ppuctrl & 0x08u) != 0u ? 0x1000u : 0x0000u;
                        tile_row = row & 0x07u;
                        pattern_address = table + tile * 16u + tile_row;
                    }
                    const std::uint8_t low = read_chr(chr_rom, pages, pattern_address);
                    const std::uint8_t high = read_chr(chr_rom, pages, pattern_address + 8u);
                    const unsigned palette_number = attributes & 0x03u;
                    const unsigned chr_page = pages[(pattern_address >> 10u) & 7u] & 0x7Fu;
                    const unsigned page_tile = (pattern_address & 0x03FFu) >> 4u;
                    const Image* replacement = pack.find(HdTileKind::kSprite, chr_page,
                                                         page_tile, palette_number);
                    for (unsigned column = 0; column < 8u; ++column) {
                        const unsigned screen_x = sprite_x + column;
                        if (screen_x >= kScreenWidth) {
                            continue;
                        }
                        if (screen_x < 8u && (state.ppumask & 0x04u) == 0u) {
                            continue;
                        }
                        const unsigned source_column = hflip ? 7u - column : column;
                        const unsigned bit = 7u - source_column;
                        const unsigned color = ((low >> bit) & 0x01u)
                            | (((high >> bit) & 0x01u) << 1u);
                        for (int sx = 0; sx < scale; ++sx) {
                            const int hx = static_cast<int>(screen_x) * scale + sx;
                            if (spr_opaque[static_cast<std::size_t>(hx)] != 0u) {
                                continue;
                            }
                            std::uint8_t pixel[4];
                            if (replacement != nullptr) {
                                const int sub_x = hflip ? scale - 1 - sx : sx;
                                const int sub_y = vflip ? scale - 1 - sy : sy;
                                const int image_x = static_cast<int>(source_column) * scale + sub_x;
                                const int image_y = static_cast<int>(tile_row) * scale + sub_y;
                                const std::uint8_t* src = replacement->pixel(image_x, image_y);
                                if (src[3] < 128u) {
                                    continue;
                                }
                                pixel[0] = src[0];
                                pixel[1] = src[1];
                                pixel[2] = src[2];
                                pixel[3] = 255u;
                            } else {
                                if (color == 0u) {
                                    continue;
                                }
                                palette_rgb(state, options, 0x10u + palette_number * 4u + color,
                                            grayscale, pixel);
                            }
                            std::copy(pixel, pixel + 4,
                                      &spr_pixels[static_cast<std::size_t>(hx) * 4u]);
                            spr_opaque[static_cast<std::size_t>(hx)] = 1u;
                            spr_behind[static_cast<std::size_t>(hx)] = behind ? 1u : 0u;
                        }
                    }
                }
            }

            // Composite and write this high-resolution row.
            const int out_y = static_cast<int>(y) * scale + sy;
            for (int hx = 0; hx < out_w; ++hx) {
                const std::size_t i = static_cast<std::size_t>(hx);
                const bool use_sprite = spr_opaque[i] != 0u
                    && (spr_behind[i] == 0u || bg_opaque[i] == 0u);
                const std::uint8_t* src = use_sprite ? &spr_pixels[i * 4u] : &bg_pixels[i * 4u];
                set_pixel(output, hx, out_y, src);
            }
        }

        if (rendering) {
            state.v = static_cast<std::uint16_t>((state.v & ~0x041Fu) | (state.t & 0x041Fu));
            increment_vertical(state.v);
        }
    }
}

} // namespace

void render_frame_enhanced(const VideoFrame& frame,
                           const std::array<std::uint8_t, kChrBytes>& chr_rom,
                           const EnhanceOptions& options,
                           Image& output) {
    if (options.hd_pack != nullptr) {
        render_hd_frame(frame, chr_rom, options, output);
        return;
    }
    const int scale = std::clamp(options.scale, 1, 16);
    // Heap: 60 KiB, and the Switch main thread stack is 1 MiB.
    const auto framebuffer = std::make_unique<Framebuffer>();
    render_frame_with_sprite_limit(frame, chr_rom, *framebuffer,
                                   options.no_flicker ? 64u : 8u, options.swap);
    Image native(static_cast<int>(kScreenWidth), static_cast<int>(kScreenHeight));
    framebuffer_to_rgba(*framebuffer, options.palette, native.rgba.data());
    if (scale == 1) {
        output = std::move(native);
    } else {
        output = scale_image(native, native.width * scale, native.height * scale,
                             options.filter);
    }
}

} // namespace recca
