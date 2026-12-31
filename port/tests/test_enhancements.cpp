#include "platform/booklet.hpp"
#include "platform/canvas.hpp"
#include "platform/manual_pages.hpp"
#include "platform/options.hpp"
#include "runtime/game_addresses.hpp"
#include "platform/overlay.hpp"
#include "platform/screen_look.hpp"
#include "platform/screens.hpp"
#include "platform/sound_wave.hpp"
#include "platform/viewport.hpp"
#include "video/chr_sheet.hpp"
#include "video/enhanced.hpp"
#include "video/hd_pack.hpp"
#include "video/image.hpp"
#include "video/picture_file.hpp"
#include "video/ppu.hpp"
#include "video/renderer.hpp"
#include "video/scaler.hpp"
#include "video/smoother.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <set>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

namespace {

using recca::EnhanceOptions;
using recca::Framebuffer;
using recca::HdPack;
using recca::Image;
using recca::kChrBytes;
using recca::kScreenHeight;
using recca::kScreenWidth;
using recca::ScaleFilter;
using recca::VideoFrame;
using recca::VideoState;

int failures = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "test_enhancements: %s\n", message);
        ++failures;
    }
}

std::array<std::uint8_t, 64> solid_pattern(std::uint8_t color) {
    std::array<std::uint8_t, 64> pattern{};
    pattern.fill(color);
    return pattern;
}

void put_tile(recca::ChrRom& chr, unsigned ppu_addr,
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

std::uint8_t framebuffer_pixel(const Framebuffer& fb, unsigned x, unsigned y) {
    return fb[y * kScreenWidth + x];
}

void test_image_png() {
    Image source(4, 3);
    for (int y = 0; y < source.height; ++y) {
        for (int x = 0; x < source.width; ++x) {
            std::uint8_t* p = source.pixel(x, y);
            p[0] = static_cast<std::uint8_t>(x * 50 + y * 7);
            p[1] = static_cast<std::uint8_t>(y * 80 + x);
            p[2] = static_cast<std::uint8_t>(200 - x * 17 - y * 9);
            p[3] = static_cast<std::uint8_t>(x == 0 ? 0 : (x == 1 ? 127 : 255));
        }
    }
    std::vector<std::uint8_t> encoded;
    std::string error;
    check(recca::encode_png(source, encoded, &error), "encode_png succeeds");
    Image decoded;
    check(recca::decode_png(encoded.data(), encoded.size(), decoded, &error),
          "decode_png roundtrip succeeds");
    check(decoded.width == source.width && decoded.height == source.height,
          "PNG roundtrip dimensions");
    check(decoded.rgba == source.rgba, "PNG roundtrip pixels");

    // Standard zlib-compressed RGB PNG fixture (3x2, filters None and Sub).
    static const std::uint8_t fixture[] = {
        0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A,
        0x00, 0x00, 0x00, 0x0D, 0x49, 0x48, 0x44, 0x52,
        0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x02,
        0x08, 0x02, 0x00, 0x00, 0x00, 0x12, 0x16, 0xF1,
        0x4D, 0x00, 0x00, 0x00, 0x14, 0x49, 0x44, 0x41,
        0x54, 0x78, 0xDA, 0x63, 0xF8, 0xCF, 0xC0, 0xC0,
        0x00, 0xC6, 0x8C, 0x5C, 0x22, 0x72, 0x10, 0x00,
        0x00, 0x31, 0x33, 0x03, 0xEF, 0xF6, 0x10, 0x90,
        0x1B, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4E,
        0x44, 0xAE, 0x42, 0x60, 0x82,
    };
    Image compressed;
    error.clear();
    check(recca::decode_png(fixture, sizeof(fixture), compressed, &error),
          "decode compressed RGB PNG fixture");
    check(compressed.width == 3 && compressed.height == 2,
          "compressed PNG dimensions");
    if (compressed.width == 3 && compressed.height == 2) {
        const std::uint8_t* p = compressed.pixel(0, 0);
        check(p[0] == 255 && p[1] == 0 && p[2] == 0 && p[3] == 255,
              "compressed PNG row 0 pixel 0");
        p = compressed.pixel(2, 0);
        check(p[0] == 0 && p[1] == 0 && p[2] == 255, "compressed PNG row 0 pixel 2");
        p = compressed.pixel(1, 1);
        check(p[0] == 40 && p[1] == 50 && p[2] == 60, "compressed PNG Sub filter row 1");
    }
    Image bad;
    check(!recca::decode_png(fixture, 10u, bad, &error),
          "truncated PNG is rejected");
}

void test_scaler() {
    Image src(2, 1);
    std::uint8_t* a = src.pixel(0, 0);
    a[0] = a[1] = a[2] = 0; a[3] = 255;
    std::uint8_t* b = src.pixel(1, 0);
    b[0] = b[1] = b[2] = 255; b[3] = 255;
    Image nearest = recca::scale_image(src, 4, 1, ScaleFilter::kNearest);
    check(nearest.width == 4 && nearest.height == 1, "nearest scaler dimensions");
    check(nearest.pixel(0, 0)[0] == 0 && nearest.pixel(1, 0)[0] == 0
              && nearest.pixel(2, 0)[0] == 255 && nearest.pixel(3, 0)[0] == 255,
          "nearest scaler pixel blocks");
    Image linear = recca::scale_image(src, 4, 1, ScaleFilter::kBilinear);
    check(linear.pixel(0, 0)[0] == 0 && linear.pixel(3, 0)[0] == 255,
          "bilinear scaler edge pixels");
    check(linear.pixel(1, 0)[0] > 0 && linear.pixel(1, 0)[0] < 128,
          "bilinear scaler left interior");
    check(linear.pixel(2, 0)[0] > 128 && linear.pixel(2, 0)[0] < 255,
          "bilinear scaler right interior");
    Image integer = recca::scale_integer(src, 3);
    check(integer.width == 6 && integer.height == 3, "integer scaler dimensions");
    check(integer.pixel(2, 1)[0] == 0 && integer.pixel(3, 1)[0] == 255,
          "integer scaler pixel blocks");
}

void make_background_state(VideoState& state) {
    state.power_on();
    state.vram[state.map_nametable(0, 0)] = 0;
    state.vram[state.map_nametable(0, 1)] = 1;
    state.palette[0] = 0x0F;
    state.palette[1] = 0x16;
    state.palette[2] = 0x2A;
    state.palette[3] = 0x12;
    state.ppumask = 0x0A;  // background on, left background on
    state.ppuctrl = 0x00;
}

void test_enhanced_off_and_no_flicker() {
    VideoState bg_state;
    make_background_state(bg_state);
    recca::ChrRom chr{};
    put_tile(chr, 0x10, solid_pattern(1));
    VideoFrame bg_frame;
    bg_frame.start = bg_state;
    Framebuffer reference{};
    recca::render_frame(bg_frame, chr, reference);
    std::array<std::uint8_t, kScreenWidth * kScreenHeight * 3> rgb{};
    recca::framebuffer_to_rgb(reference, rgb);

    EnhanceOptions off;
    Image image;
    recca::render_frame_enhanced(bg_frame, chr, off, image);
    check(image.width == static_cast<int>(kScreenWidth)
              && image.height == static_cast<int>(kScreenHeight),
          "enhanced off output size");
    bool identical = image.rgba.size() == kScreenWidth * kScreenHeight * 4u;
    if (identical) {
        for (unsigned i = 0; i < kScreenWidth * kScreenHeight; ++i) {
            if (image.rgba[i * 4u] != rgb[i * 3u]
                || image.rgba[i * 4u + 1u] != rgb[i * 3u + 1u]
                || image.rgba[i * 4u + 2u] != rgb[i * 3u + 2u]
                || image.rgba[i * 4u + 3u] != 255u) {
                identical = false;
                break;
            }
        }
    }
    check(identical, "all enhancements off matches authentic RGB output");

    EnhanceOptions doubled = off;
    doubled.scale = 2;
    Image scaled;
    recca::render_frame_enhanced(bg_frame, chr, doubled, scaled);
    check(scaled.width == 512 && scaled.height == 480, "software scale 2 dimensions");
    check(scaled.pixel(16, 0)[0] == image.pixel(8, 0)[0]
              && scaled.pixel(17, 0)[1] == image.pixel(8, 0)[1],
          "software nearest scale 2 samples native pixels");

    // Nine sprites on one line: authentic hides the ninth, no-flicker shows it.
    VideoState sprite_state;
    sprite_state.power_on();
    sprite_state.ppumask = 0x14;  // sprites on, left sprites on
    sprite_state.palette[0] = 0x0F;
    sprite_state.palette[0x11] = 0x2A;
    for (unsigned i = 0; i < 9u; ++i) {
        sprite_state.oam[i * 4u] = 10u;      // sprite_y = 11
        sprite_state.oam[i * 4u + 1u] = 2u;  // tile 2 at CHR 0x20
        sprite_state.oam[i * 4u + 2u] = 0u;
        sprite_state.oam[i * 4u + 3u] = static_cast<std::uint8_t>(i * 16u);
    }
    recca::ChrRom sprite_chr{};
    put_tile(sprite_chr, 0x20, solid_pattern(1));
    VideoFrame sprite_frame;
    sprite_frame.start = sprite_state;
    Framebuffer authentic{};
    recca::render_frame(sprite_frame, sprite_chr, authentic);
    check(framebuffer_pixel(authentic, 128, 11) == 0x0F,
          "authentic sprite limit hides the ninth sprite");
    check(framebuffer_pixel(authentic, 0, 11) == 0x2A,
          "authentic sprite limit shows the first sprite");

    // The two layers put together are the same picture, whatever is in front.
    for (const std::uint8_t attributes : {std::uint8_t{0x00}, std::uint8_t{0x20}}) {
        VideoFrame both = bg_frame;
        both.start.ppumask |= 0x14u;
        both.start.oam = sprite_state.oam;
        for (unsigned i = 0; i < 9u; ++i) {
            both.start.oam[i * 4u + 2u] = attributes;
        }
        put_tile(chr, 0x20, solid_pattern(1));
        Framebuffer whole{};
        recca::render_frame(both, chr, whole);
        const auto layers = std::make_unique<recca::FrameLayers>();
        recca::render_frame_layers(both, chr, *layers, 8u);
        using recca::FrameLayers;
        bool same = true;
        for (std::size_t i = 0; i < whole.size(); ++i) {
            const std::uint8_t back = layers->background[i];
            const std::uint8_t sprite = layers->sprites[i];
            const bool front = sprite != FrameLayers::kNoSprite
                && ((sprite & FrameLayers::kFlag) == 0u || (back & FrameLayers::kFlag) != 0u);
            same = same && ((front ? sprite : back) & 0x3Fu) == whole[i];
        }
        check(same, "layers match the normal picture");
    }

    EnhanceOptions no_flicker = off;
    no_flicker.no_flicker = true;
    Image unflickered;
    recca::render_frame_enhanced(sprite_frame, sprite_chr, no_flicker, unflickered);
    const std::uint8_t* visible = unflickered.pixel(128, 11);
    const std::uint32_t expected_rgb = recca::default_nes_palette()[0x2A];
    check(visible[0] == static_cast<std::uint8_t>((expected_rgb >> 16u) & 0xFFu)
              && visible[1] == static_cast<std::uint8_t>((expected_rgb >> 8u) & 0xFFu)
              && visible[2] == static_cast<std::uint8_t>(expected_rgb & 0xFFu),
          "no-flicker draws the ninth sprite");
}

// The stairs of a slanted edge get rounder, straight edges stay as they are, and the
// layers together match the normal picture.
void test_smoother() {
    using recca::FrameLayers;
    const auto layers = std::make_unique<FrameLayers>();
    layers->background.fill(0x0Fu | FrameLayers::kFlag);
    layers->sprites.fill(FrameLayers::kNoSprite);
    for (unsigned y = 0; y < 16u; ++y) {
        for (unsigned x = 0; x <= y; ++x) {
            layers->background[(100u + y) * kScreenWidth + x + 100u] = 0x30u;
        }
    }
    layers->sprites[10u * kScreenWidth + 10u] = 0x16u;
    layers->sprites[105u * kScreenWidth + 101u] = 0x16u | FrameLayers::kFlag; // behind
    const recca::Palette& palette = recca::default_nes_palette();
    const auto red = [&](unsigned color) {
        return static_cast<std::uint8_t>((palette[color] >> 16u) & 0xFFu);
    };
    recca::Smoother smoother;
    for (const int scale : {2, 3, 4}) {
        Image image;
        smoother.render(*layers, palette, scale, image);
        check(image.width == 256 * scale && image.height == 240 * scale, "smoothed size");
        // The upper right corner of a step, which was a full square, is cut off.
        check(image.pixel(106 * scale - 1, 105 * scale)[0] == red(0x0Fu)
                  && image.pixel(105 * scale, 106 * scale - 1)[0] == red(0x30u),
              "a stair is rounded");
        check(image.pixel(100 * scale, 108 * scale)[0] == red(0x30u)
                  && image.pixel(100 * scale - 1, 108 * scale)[0] == red(0x0Fu),
              "a straight edge stays");
        check(image.pixel(10 * scale + scale / 2, 10 * scale + scale / 2)[0] == red(0x16u),
              "a sprite in front");
        check(image.pixel(101 * scale + scale / 2, 105 * scale + scale / 2)[0] == red(0x30u),
              "a sprite behind the background");
    }
}

void test_palettes() {
    static_assert(recca::swap_hue(0x21, 0) == 0x21, "no swap");
    static_assert(recca::swap_hue(0x2C, 1) == 0x21, "hues go round");
    static_assert(recca::swap_hue(0x30, 5) == 0x30 && recca::swap_hue(0x0F, 5) == 0x0F
                      && recca::swap_hue(0x1D, 5) == 0x1D, "greys stay");

    const std::vector<recca::NamedPalette> palettes = recca::built_in_palettes();
    check(palettes.front().colors == recca::default_nes_palette(), "default palette is first");
    for (const recca::NamedPalette& palette : palettes) {
        const std::uint32_t black = palette.colors[0x0F];
        const std::uint32_t white = palette.colors[0x30];
        check((white & 0xFFu) >= (black & 0xFFu) && (white >> 16u) > (black >> 16u),
              palette.name.c_str());
    }

    const auto arcade = std::find_if(palettes.begin(), palettes.end(),
        [](const recca::NamedPalette& palette) { return palette.name == "PLAYCHOICE-10"; });
    check(arcade != palettes.end() && arcade->colors[0x00] == 0x6D6D6Du
              && arcade->colors[0x16] == 0xFF0000u && arcade->colors[0x30] == 0xFFFFFFu,
          "PlayChoice-10 colours");

    // .pal files: 192 bytes, or a multiple with one set per emphasis mode.
    const std::string path = (std::filesystem::temp_directory_path()
        / "recca_test.pal").string();
    recca::Palette loaded{};
    for (const std::size_t size : {std::size_t{192}, std::size_t{1536}, std::size_t{191},
                                   std::size_t{200}, std::size_t{0}}) {
        std::string bytes(size, '\0');
        for (std::size_t i = 0; i < size; ++i) {
            bytes[i] = static_cast<char>(i & 0xFFu);
        }
        std::ofstream(path, std::ios::binary) << bytes;
        const bool good = size % 192u == 0u && size != 0u;
        check(recca::load_palette_file(path, loaded) == good, "palette file size");
        check(!good || (loaded[0] == 0x000102u && loaded[63] == 0xBDBEBFu),
              "palette file colours");
    }
    std::error_code code;
    std::filesystem::remove(path, code);
    check(!recca::load_palette_file(path, loaded), "missing palette file");

    // The swaps touch their own layer only, in both renderers.
    VideoFrame frame;
    frame.start.power_on();
    frame.start.ppumask = 0x1Eu;
    frame.start.palette[0x00] = 0x21u;
    frame.start.palette[0x11] = 0x2Cu;
    frame.start.oam.fill(0xFFu);
    frame.start.oam[0] = 9u;
    frame.start.oam[1] = 0u;
    frame.start.oam[2] = 0u;
    frame.start.oam[3] = 100u;
    // Tile 0 of every page is a solid row; tile 1 stays empty for the background.
    std::array<std::uint8_t, recca::kChrBytes> chr{};
    for (std::size_t page = 0; page < recca::kChrBytes; page += 0x400u) {
        std::fill_n(chr.begin() + static_cast<std::ptrdiff_t>(page), 8, std::uint8_t{0xFF});
    }
    frame.start.vram.fill(1u);
    Framebuffer plain{};
    Framebuffer swapped{};
    recca::render_frame_with_sprite_limit(frame, chr, plain, 8u);
    recca::render_frame_with_sprite_limit(frame, chr, swapped, 8u, {2, 1});
    check(framebuffer_pixel(plain, 50, 50) == 0x21 && framebuffer_pixel(plain, 100, 10) == 0x2C,
          "test picture");
    check(framebuffer_pixel(swapped, 50, 50) == 0x23
              && framebuffer_pixel(swapped, 100, 10) == 0x21, "swapped picture");

    recca::HdPack empty_pack;
    EnhanceOptions options;
    options.hd_pack = &empty_pack;
    options.swap = {2, 1};
    options.palette = palettes.back().colors;
    Image hd;
    recca::render_frame_enhanced(frame, chr, options, hd);
    Image flat(hd.width, hd.height);
    recca::framebuffer_to_rgba(swapped, options.palette, flat.rgba.data());
    check(hd.rgba == flat.rgba, "HD renderer uses the same colours");
}

void write_text(const std::filesystem::path& path, const std::string& text) {
    std::ofstream file(path, std::ios::binary);
    file << text;
}

void test_hd_pack_and_hd_render() {
    const std::filesystem::path root = std::filesystem::temp_directory_path()
        / "recca_test_hd_pack";
    std::error_code code;
    std::filesystem::remove_all(root, code);
    std::filesystem::create_directories(root, code);
    Image tile(16, 16);
    for (int y = 0; y < tile.height; ++y) {
        for (int x = 0; x < tile.width; ++x) {
            std::uint8_t* p = tile.pixel(x, y);
            p[0] = 200; p[1] = 10; p[2] = 20;
            p[3] = (x == 0 && y == 0) ? 0u : 255u;
        }
    }
    std::string error;
    check(recca::save_png((root / "tile.png").string(), tile, &error),
          "write HD pack tile PNG");
    write_text(root / "hires.txt",
               "# test pack\n"
               "bg:00:01:00=tile.png\n"
               "spr:00:02:01=tile.png\n");
    HdPack pack;
    error.clear();
    check(recca::load_hd_pack(root.string(), pack, &error), "load HD pack");
    check(pack.scale == 2, "HD pack scale is 2");
    check(pack.tiles.size() == 2u, "HD pack entry count");
    check(pack.find(recca::HdTileKind::kBackground, 0, 1, 0) != nullptr,
          "HD pack finds background replacement");
    check(pack.find(recca::HdTileKind::kBackground, 0, 1, 1) == nullptr,
          "HD pack misses unmatched palette");
    check(!recca::load_hd_pack((root / "missing").string(), pack, &error),
          "missing HD pack manifest is rejected");

    const std::filesystem::path bad_root = root / "bad";
    std::filesystem::create_directories(bad_root, code);
    write_text(bad_root / "hires.txt", "bg:00:01:00=../tile.png\n");
    check(!recca::load_hd_pack(bad_root.string(), pack, &error),
          "HD pack rejects parent-relative image path");

    // Loaded pack was overwritten by failed loads? load_hd_pack only commits on success.
    HdPack valid;
    error.clear();
    check(recca::load_hd_pack(root.string(), valid, &error), "reload HD pack");

    VideoState state;
    make_background_state(state);
    recca::ChrRom chr{};
    put_tile(chr, 0x10, solid_pattern(1));
    VideoFrame frame;
    frame.start = state;
    EnhanceOptions options;
    options.hd_pack = &valid;
    Image hd;
    recca::render_frame_enhanced(frame, chr, options, hd);
    check(hd.width == 512 && hd.height == 480, "HD render dimensions");
    const std::uint8_t* replaced = hd.pixel(20, 4);  // native (10, 2)
    check(replaced[0] == 200 && replaced[1] == 10 && replaced[2] == 20,
          "HD render uses replacement tile pixels");
    const std::uint8_t* transparent = hd.pixel(8, 0);  // image (0, 0) alpha 0
    check(!(transparent[0] == 200 && transparent[1] == 10 && transparent[2] == 20),
          "HD replacement alpha 0 falls back to native pixel");
    const std::uint8_t* backdrop = hd.pixel(4, 4);  // native (2, 2)
    check(backdrop[0] == transparent[0] || backdrop[1] != 10,
          "HD render keeps native buckets without replacement");
    std::filesystem::remove_all(root, code);
}

void test_chr_sheet() {
    recca::ChrRom chr{};
    for (std::size_t i = 0; i < chr.size(); ++i) {
        chr[i] = static_cast<std::uint8_t>((i * 37u + 11u) & 0xFFu);
    }
    Image sheet = recca::export_chr_sheet(chr);
    check(sheet.width == recca::kChrSheetWidth
              && sheet.height == recca::kChrSheetHeight,
          "CHR sheet export dimensions");
    recca::ChrRom imported{};
    std::string error;
    check(recca::import_chr_sheet(sheet, imported, &error), "CHR sheet import");
    check(imported == chr, "CHR sheet export/import roundtrip");

    // Editing the top-left pixel of tile 0 to white sets both 2bpp bits.
    std::uint8_t* corner = sheet.pixel(0, 0);
    corner[0] = corner[1] = corner[2] = 255;
    corner[3] = 255;
    check(recca::import_chr_sheet(sheet, imported, &error), "edited CHR sheet import");
    check((imported[0] & 0x80u) != 0u && (imported[8] & 0x80u) != 0u,
          "CHR sheet edit updates both bitplanes");

    const std::filesystem::path path = std::filesystem::temp_directory_path()
        / "recca_test_chr_sheet.png";
    error.clear();
    check(recca::export_chr_sheet_file(path.string(), chr, &error),
          "save CHR sheet PNG");
    recca::ChrRom loaded{};
    error.clear();
    check(recca::import_chr_sheet_file(path.string(), loaded, &error),
          "load CHR sheet PNG");
    check(loaded == chr, "CHR sheet file roundtrip");
    std::error_code code;
    std::filesystem::remove(path, code);

    Image wrong(10, 10);
    check(!recca::import_chr_sheet(wrong, loaded, &error),
          "wrong-size CHR sheet is rejected");
}

// An NSF file with nothing but its header, in a folder of its own.  Returns the folder.
std::string make_nsf(const std::string& name, int songs, int first_song) {
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / "recca_test_nsf";
    std::filesystem::create_directories(folder);
    std::array<unsigned char, 0x81> data{'N', 'E', 'S', 'M', 0x1A, 1};
    data[6] = static_cast<unsigned char>(songs);
    data[7] = static_cast<unsigned char>(first_song);
    data[9] = data[11] = data[13] = 0x80u; // load, init and play at $8000
    if (std::FILE* const file = std::fopen((folder / name).c_str(), "wb")) {
        std::fwrite(data.data(), 1, data.size(), file);
        std::fclose(file);
    }
    return folder.string();
}

// Select an item on the current page.
void select(recca::platform::OptionsMenu& menu, const recca::platform::Settings& settings,
            recca::platform::MenuItem item) {
    for (std::size_t i = 0; i < menu.items(settings).size(); ++i) {
        if (menu.selected_item(settings) == item) {
            return;
        }
        menu.move(settings, 1);
    }
    check(false, "menu item is not on this page");
}

void test_options_menu() {
    using namespace recca::platform;
    Settings settings;
    OptionsMenu menu;
    check(!menu.is_open(), "menu starts closed");
    menu.open();
    check(menu.is_open() && menu.page() == MenuPage::kMain
              && menu.selected_item(settings) == MenuItem::kResume,
          "menu opens on RESUME");
    menu.move(settings, -1);
    check(menu.selected_item(settings) == MenuItem::kExit, "selection wraps");

    check(menu.activate(settings) == MenuAction::kNone && menu.is_open(),
          "EXIT asks for a second press");
    menu.move(settings, 1);
    menu.move(settings, -1);
    check(menu.activate(settings) == MenuAction::kNone, "moving away cancels EXIT");
    check(menu.activate(settings) == MenuAction::kExit && !menu.is_open(),
          "second press exits");

    menu.open();
    const auto has = [&](MenuItem item) {
        const std::vector<MenuItem> items = menu.items(settings);
        return std::find(items.begin(), items.end(), item) != items.end();
    };
    select(menu, settings, MenuItem::kLoadState);
    check(menu.activate(settings) == MenuAction::kNone && menu.is_open(), "nothing is saved yet");
    menu.adjust(settings, 1);
    check(settings.state_slot == 1 && menu.value(settings, MenuItem::kSaveState) == "2: EMPTY",
          "another place for a state");
    settings.state_titles[1] = "STAGE 2  00:41";
    check(menu.activate(settings) == MenuAction::kLoadState, "LOAD STATE");
    menu.open();

    // The random game
    select(menu, settings, MenuItem::kPlay);
    menu.activate(settings);
    check(!has(MenuItem::kRandom) && !has(MenuItem::kBossRush), "only with the original game");
    settings.can_shuffle = true;
    select(menu, settings, MenuItem::kRandom);
    menu.activate(settings);
    settings.boot.random = kRandomParts;
    select(menu, settings, MenuItem::kShuffleMusic);
    menu.adjust(settings, 1);
    select(menu, settings, MenuItem::kStartGame);
    check(menu.activate(settings) == MenuAction::kStartGame && settings.boot.mode == StartMode::kRandom
              && (settings.boot.random & kRandomParts) == (kRandomParts & ~kRandomMusic)
              && (settings.boot.random & kRandomBits) != 0u,
          "a new game keeps what is shuffled");
    const std::uint32_t last_code = settings.boot.random;
    settings.random_kind = RandomKind::kCode;
    menu.open();
    select(menu, settings, MenuItem::kPlay);
    menu.activate(settings);
    select(menu, settings, MenuItem::kRandom);
    menu.activate(settings);
    select(menu, settings, MenuItem::kStartGame);
    menu.activate(settings);
    check(settings.boot.random == last_code, "the same code again");
    settings = Settings{};
    menu.open();
    check(!has(MenuItem::kSameCode) && menu.title() == "RECCA - PAUSED", "not in a random game");
    menu.set_random_run("K7Q-X2M");
    check(menu.title() == "RANDOM GAME  K7Q-X2M" && has(MenuItem::kNewCode), "the code in the menu");
    select(menu, settings, MenuItem::kSameCode);
    check(menu.activate(settings) == MenuAction::kSameCode && !menu.is_open(), "the same code again");
    menu.set_random_run("");
    menu.open();

    select(menu, settings, MenuItem::kVideo);
    menu.activate(settings);
    check(menu.page() == MenuPage::kVideo, "video page opens");
    check(!has(MenuItem::kHdPack) && !has(MenuItem::kCustomSprites),
          "items without assets are hidden");
    settings.has_hd_pack = true;
    settings.has_custom_sprites = true;
    check(has(MenuItem::kHdPack) && has(MenuItem::kCustomSprites),
          "items with assets are shown");
    select(menu, settings, MenuItem::kFilters);
    menu.activate(settings);
    check(menu.page() == MenuPage::kFilters && menu.picture(settings).live,
          "the game is visible beside the filters");
    select(menu, settings, MenuItem::kFilter);
    menu.adjust(settings, -1);
    check(settings.filter == Filter::kSmooth, "values wrap backwards");
    menu.activate(settings);
    check(settings.filter == Filter::kNearest, "A steps forwards");
    select(menu, settings, MenuItem::kScanlines);
    menu.adjust(settings, 1);
    check(settings.look.scanlines == 25
              && menu.value(settings, MenuItem::kScanlines) == "25%",
          "scanline step");
    check(menu.value(settings, MenuItem::kScreenLook) == "YOUR OWN", "a look with no name");
    select(menu, settings, MenuItem::kScreenLook);
    menu.adjust(settings, 1);
    menu.adjust(settings, 1);
    check(settings.look == kLooks[1].look
              && menu.value(settings, MenuItem::kScreenLook) == kLooks[1].name,
          "a look sets all of its parts");
    menu.back(settings);
    check(menu.page() == MenuPage::kVideo
              && menu.selected_item(settings) == MenuItem::kFilters,
          "B returns from FILTERS to VIDEO");
    menu.back(settings);
    check(menu.is_open() && menu.page() == MenuPage::kMain
              && menu.selected_item(settings) == MenuItem::kVideo,
          "B returns to the item that opened the page");

    // Each mode has a window with its own settings, a picture and START.
    const auto open_window = [&](MenuItem opener) {
        menu.open();
        select(menu, settings, MenuItem::kPlay);
        menu.activate(settings);
        select(menu, settings, opener);
        check(!menu.picture(settings).shown, "the PLAY page has no picture");
        menu.activate(settings);
    };
    open_window(MenuItem::kBossPractice);
    check(menu.page() == MenuPage::kBossPractice && has(MenuItem::kBoss)
              && !has(MenuItem::kStage), "boss practice window");
    select(menu, settings, MenuItem::kBoss);
    menu.adjust(settings, -1);
    check(settings.boot.boss == kBossCount
              && menu.value(settings, MenuItem::kBoss) == "FINAL BOSS",
          "bosses wrap");
    const MenuPicture boss_picture = menu.picture(settings);
    check(boss_picture.shown && !boss_picture.current_game
              && boss_picture.boot.mode == StartMode::kBossPractice
              && boss_picture.boot.boss == kBossCount
              && settings.boot.mode == StartMode::kNormal,
          "the picture follows the boss and starts nothing");
    menu.back(settings);
    check(menu.page() == MenuPage::kPlay
              && menu.selected_item(settings) == MenuItem::kBossPractice,
          "B returns from a window to PLAY");
    const std::pair<MenuItem, StartMode> windows[] = {
        {MenuItem::kStageSelect, StartMode::kNormal},
        {MenuItem::kBossPractice, StartMode::kBossPractice},
        {MenuItem::kScoreAttack, StartMode::kScoreAttack},
        {MenuItem::kTimeAttack, StartMode::kTimeAttack},
        {MenuItem::kZankiMode, StartMode::kZankiAttack},
    };
    for (const auto& [opener, mode] : windows) {
        open_window(opener);
        select(menu, settings, MenuItem::kStartGame);
        check(menu.activate(settings) == MenuAction::kStartGame && !menu.is_open()
                  && settings.boot.mode == mode,
              start_mode_name(mode));
    }
    menu.open();
    select(menu, settings, MenuItem::kPlay);
    menu.activate(settings);
    select(menu, settings, MenuItem::kSoundTest);
    check(menu.activate(settings) == MenuAction::kStartGame
              && settings.boot.mode == StartMode::kSoundTest, "sound test starts at once");

    // Checkboxes flip with every key.
    menu.open();
    select(menu, settings, MenuItem::kOptions);
    menu.activate(settings);
    select(menu, settings, MenuItem::kUnusedEnemies);
    menu.activate(settings);
    check(menu.value(settings, MenuItem::kIntro) == "[X]"
              && menu.value(settings, MenuItem::kEnemy3E) == "[ ]", "checkboxes");
    select(menu, settings, MenuItem::kEnemy3E);
    menu.activate(settings);
    check(settings.enemy_3e && !settings.enemy_00, "A ticks a checkbox");
    check(menu.picture(settings).shown && menu.picture(settings).boot.unused_enemy == 2
              && menu.story(settings) != nullptr, "a picture and a text for the enemy");
    menu.adjust(settings, -1);
    check(!settings.enemy_3e, "left clears it");

    // Any game track can play a file from the music folder.
    const std::string folder = make_nsf("MANY.NSF", 255, 7);
    settings.music_files = std::make_shared<const MusicLibrary>(
        folder, std::vector<std::string>{"ONE.NSF", "MANY.NSF"});
    const auto open_music_page = [&] {
        menu.open();
        select(menu, settings, MenuItem::kAudio);
        menu.activate(settings);
        select(menu, settings, MenuItem::kChangeMusic);
        menu.activate(settings);
    };
    open_music_page();
    check(menu.page() == MenuPage::kMusic && !has(MenuItem::kSong)
              && menu.value(settings, MenuItem::kMusicFile) == "ORIGINAL",
          "tracks start with the original music");
    menu.set_track(settings, track_index(3));
    select(menu, settings, MenuItem::kMusicFile);
    menu.adjust(settings, 1);
    const MusicChoice& choice = settings.music[static_cast<std::size_t>(track_index(3))];
    check(menu.music().file == "MANY.NSF" && menu.music().song == 7 && has(MenuItem::kSong),
          "a file starts with its first song");
    check(choice.file.empty() && menu.value(settings, MenuItem::kUseMusic) == "[ ]",
          "a file that is only listened to is not used");
    select(menu, settings, MenuItem::kUseMusic);
    menu.activate(settings);
    check(choice == menu.music() && menu.value(settings, MenuItem::kUseMusic) == "[X]",
          "USE IT takes the file");
    select(menu, settings, MenuItem::kSong);
    menu.adjust(settings, 1);
    check(menu.value(settings, MenuItem::kSong) == "8 OF 255" && choice.song == 8
              && menu.value(settings, MenuItem::kUseMusic) == "[X]",
          "a song step keeps the file in use");
    select(menu, settings, MenuItem::kTrack);
    menu.adjust(settings, 1);
    check(menu.value(settings, MenuItem::kMusicFile) == "ORIGINAL"
              && menu.value(settings, MenuItem::kUseMusic) == "[X]",
          "each track has its own choice");
    menu.adjust(settings, -1);
    check(menu.value(settings, MenuItem::kSong) == "8 OF 255", "and keeps it");
    menu.back(settings);
    check(menu.page() == MenuPage::kAudio
              && menu.selected_item(settings) == MenuItem::kChangeMusic,
          "B returns from CHANGE MUSIC to AUDIO");
    open_music_page();
    select(menu, settings, MenuItem::kMusicFile);
    menu.activate(settings);
    check(menu.page() == MenuPage::kJukebox && menu.picking() == Jukebox::Picking::kMusic,
          "A opens the jukebox to choose");
    menu.take_music(settings, {"ONE.NSF", 1});
    check(menu.page() == MenuPage::kMusic && menu.music().file == "ONE.NSF"
              && menu.selected_item(settings) == MenuItem::kMusicFile,
          "the choice comes back");
    check(settings.music[static_cast<std::size_t>(menu.track())].file == "ONE.NSF",
          "and is in use at once");
    select(menu, settings, MenuItem::kRandomMusic);
    settings.music_rules.random = RandomMusic::kFolder;
    select(menu, settings, MenuItem::kMusicFolder);
    menu.activate(settings);
    check(menu.picking() == Jukebox::Picking::kFolder, "a folder for all other tracks");
    menu.take_music(settings, {"A/B/", 0});
    check(settings.music_rules.folder == "A/B/" && menu.page() == MenuPage::kMusic
              && menu.selected_item(settings) == MenuItem::kMusicFolder, "the folder is taken");

    menu.open();
    select(menu, settings, MenuItem::kColors);
    menu.activate(settings);
    settings.palette_names = {"DEFAULT", "GRAY", "A VERY LONG FILE NAME FOR A PALETTE"};
    settings.palette = "GONE";
    check(menu.value(settings, MenuItem::kPalette) == "DEFAULT",
          "a missing palette shows the first one");
    menu.adjust(settings, 1);
    check(settings.palette == "GRAY", "palette step");
    menu.adjust(settings, 1);
    check(menu.picture(settings).shown, "colors have a sample picture");

    // The longest names, for the check below.
    settings.boot.stage = kStageCount;
    settings.boot.boss = kBossCount;
    settings.boot.time_limit = kTimeLimitSteps - 1;

    // Every text fits on its row, or left of the picture.
    Canvas canvas;
    canvas.begin(1280, 720);
    const auto check_page = [&] {
        const float row = MenuView::row_right(menu.picture(settings)) - MenuView::kRowLeft;
        const float help = MenuView::help_width(menu.picture(settings));
        for (const MenuItem item : menu.items(settings)) {
            select(menu, settings, item);
            check(canvas.text_width(Font::kSmall, menu.help(settings)) <= help,
                  "help text fits");
            const std::string value = menu.value(settings, item);
            const float width = canvas.text_width(Font::kBody, menu.label(item))
                + (value.empty() ? 0.0f : canvas.text_width(Font::kBody, value)
                                              + MenuView::value_space(settings, item));
            check(width + 6.0f <= row, menu.label(item));
        }
    };
    menu.open();
    check_page();
    for (const MenuItem opener : {MenuItem::kPlay, MenuItem::kOptions, MenuItem::kVideo,
                                  MenuItem::kColors, MenuItem::kAudio,
                                  MenuItem::kControls}) {
        menu.open();
        select(menu, settings, opener);
        menu.activate(settings);
        check_page();
    }
    for (const auto& window : windows) {
        open_window(window.first);
        check_page();
    }
    const std::pair<MenuItem, MenuItem> inner_pages[] = {
        {MenuItem::kAudio, MenuItem::kExperimental},
        {MenuItem::kControls, MenuItem::kPadButtons},
        {MenuItem::kOptions, MenuItem::kUnusedEnemies},
        {MenuItem::kOverlay, MenuItem::kOverlayText},
    };
    for (const auto& [outer, inner] : inner_pages) {
        menu.open();
        select(menu, settings, outer);
        menu.activate(settings);
        select(menu, settings, inner);
        menu.activate(settings);
        check_page();
    }

    // Also with the names of all frames and the row for their second color
    const OverlayLook usual_look = settings.overlay_look;
    settings.overlay_look.frame = 2;
    for (int style = 0; style < static_cast<int>(FrameStyle::kCount); ++style) {
        settings.overlay_look.frame_style = static_cast<FrameStyle>(style);
        menu.open();
        select(menu, settings, MenuItem::kOverlay);
        menu.activate(settings);
        select(menu, settings, MenuItem::kOverlayText);
        menu.activate(settings);
        check_page();
    }
    settings.overlay_look = usual_look;

    // Every button can be set, but one always opens the menu.
    menu.open();
    select(menu, settings, MenuItem::kControls);
    menu.activate(settings);
    select(menu, settings, MenuItem::kPadButtons);
    menu.activate(settings);
    const auto action = [&settings](PadButton button) {
        return settings.pad_map[static_cast<std::size_t>(button)];
    };
    select(menu, settings, MenuItem::kPadZL);
    menu.adjust(settings, 1);
    check(action(PadButton::kZL) == PadAction::kNextMusic, "a button gets another action");
    select(menu, settings, MenuItem::kPadL);
    menu.adjust(settings, 1);
    check(action(PadButton::kL) != PadAction::kMenu, "one of two menu buttons");
    select(menu, settings, MenuItem::kPadR);
    menu.adjust(settings, 1);
    check(action(PadButton::kR) == PadAction::kMenu, "the last menu button stays");
    select(menu, settings, MenuItem::kPadDefaults);
    menu.activate(settings);
    check(settings.pad_map == kDefaultPadMap, "back to normal");
    open_music_page();
    settings.music_rules.random = RandomMusic::kFolder;
    settings.music_rules.folder = "A FOLDER WITH A VERY LONG NAME/AND ANOTHER ONE/";
    check_page();
    settings.background_files = {"A VERY LONG FILE NAME FOR A PICTURE.JPEG"};
    settings.background = settings.background_files.front();
    menu.open();
    select(menu, settings, MenuItem::kVideo);
    menu.activate(settings);
    check_page();
    select(menu, settings, MenuItem::kFilters);
    menu.activate(settings);
    for (int dots = 0; dots < static_cast<int>(Dots::kCount); ++dots) {
        settings.look.dots = static_cast<Dots>(dots);
        check_page();
    }

    // Every part at one place, so that ORDER and JOIN show.
    const OverlayLayout parts;
    for (const OverlayItem& part : parts.items()) {
        settings.overlay.item(part.part).place = Place::kBottomMiddle;
    }
    menu.open();
    select(menu, settings, MenuItem::kOverlay);
    menu.activate(settings);
    check_page();
    check(menu.value(settings, MenuItem::kLayout) == "YOUR OWN", "a layout with no name");
    select(menu, settings, MenuItem::kLives);
    menu.activate(settings);
    check(menu.page() == MenuPage::kOverlayPart && has(MenuItem::kJoin), "A opens a part");
    check_page();
    const int before = settings.overlay.position(OverlayPart::kLives);
    select(menu, settings, MenuItem::kOrder);
    menu.adjust(settings, -1);
    check(settings.overlay.position(OverlayPart::kLives) == before - 1, "a part moves up");
    select(menu, settings, MenuItem::kJoin);
    menu.activate(settings);
    check(settings.overlay.item(OverlayPart::kLives).joined == Join::kBeside,
          "a part joins the one before");
    select(menu, settings, MenuItem::kPartSize);
    menu.adjust(settings, 1);
    check(settings.overlay.item(settings.overlay.leader(OverlayPart::kLives)).size == 1,
          "a size of its own, for the whole box");

    // Moving the box moves its first part; B undoes, A keeps.
    const OverlayPart first = settings.overlay.leader(OverlayPart::kLives);
    select(menu, settings, MenuItem::kMovePart);
    menu.activate(settings);
    check(menu.picture(settings).arrange && menu.carrying(), "the box is picked up");
    const Area screen{0.0f, 0.0f, 640.0f, 360.0f};
    const Area spot{40.0f, 24.0f, 100.0f, 20.0f};
    menu.put(settings, spot, screen);
    check(settings.overlay.item(first).pinned && settings.overlay.item(first).x == 40
              && settings.overlay.item(first).y == 24
              && settings.overlay.item(first).place == Place::kTopLeft
              && settings.overlay.leader(OverlayPart::kLives) == first,
          "the box moves with all its parts");
    menu.back(settings);
    check(!settings.overlay.item(first).pinned
              && settings.overlay.item(first).place == Place::kBottomMiddle,
          "B puts it back");
    if (menu.page() != MenuPage::kOverlayPart) {
        menu.back(settings);
    }
    check(menu.page() == MenuPage::kOverlayPart, "B returns to the part");
    select(menu, settings, MenuItem::kMovePart);
    menu.activate(settings);
    menu.put(settings, spot, screen);
    menu.activate(settings);
    check(!menu.carrying() && settings.overlay.item(first).x == 40, "A keeps the place");
    while (menu.page() != MenuPage::kOverlayPart) {
        menu.back(settings);
    }
    menu.back(settings);
    check(menu.page() == MenuPage::kOverlay
              && menu.selected_item(settings) == MenuItem::kLives,
          "B returns to the part, wherever it moved");
    select(menu, settings, MenuItem::kLayout);
    menu.adjust(settings, 1);
    check(settings.overlay.to_text() != OverlayLayout().to_text()
              || menu.value(settings, MenuItem::kLayout) == kLayouts[0].name,
          "a ready-made layout");
    while (menu.value(settings, MenuItem::kLayout) != "YOUR OWN") {
        menu.adjust(settings, 1);
    }
    check(settings.overlay.item(first).x == 40, "the own layout comes back after the presets");

    // On the page that shows the overlay itself: sizes, and boxes that join and part.
    settings.overlay.from_text("score1h40v8 time3");
    menu.open();
    select(menu, settings, MenuItem::kOverlay);
    menu.activate(settings);
    select(menu, settings, MenuItem::kArrange);
    menu.activate(settings);
    while (menu.part() != OverlayPart::kTime) {
        menu.choose_next(settings, 1);
    }
    menu.resize(settings, 1);
    check(settings.overlay.item(OverlayPart::kTime).size
              == static_cast<int>(settings.overlay_size) + 2, "one size larger than the rest");
    using Side = OptionsMenu::Side;
    const std::string apart = settings.overlay.to_text();
    menu.activate(settings);
    menu.start_join(settings);
    menu.join_with(settings, OverlayPart::kScore, Side::kBelow);
    check(menu.joining() && menu.part() == OverlayPart::kScore
              && settings.overlay.item(OverlayPart::kTime).joined == Join::kBelow
              && settings.overlay.item(OverlayPart::kTime).place == Place::kTopLeft,
          "a box goes below another one");
    check(menu.join_text() == "TIME BELOW SCORE", "the page says so");
    menu.turn_join(settings);
    check(settings.overlay.item(OverlayPart::kTime).joined == Join::kBeside, "then beside it");
    menu.turn_join(settings);
    check(menu.part() == OverlayPart::kTime
              && settings.overlay.item(OverlayPart::kScore).joined == Join::kBelow
              && settings.overlay.item(OverlayPart::kTime).pinned
              && settings.overlay.item(OverlayPart::kTime).x == 40, "then above it, at its place");
    menu.back(settings);
    check(!menu.joining() && menu.carrying() && menu.part() == OverlayPart::kTime
              && settings.overlay.to_text() == apart, "B leaves both as they were");
    menu.start_join(settings);
    menu.join_with(settings, OverlayPart::kScore, Side::kRight);
    menu.activate(settings);
    check(!menu.joining() && !menu.carrying()
              && settings.overlay.leader(OverlayPart::kTime) == OverlayPart::kScore, "A keeps it");
    menu.start_join(settings);
    const std::string joined = settings.overlay.to_text();
    settings.overlay.item(OverlayPart::kScore).size = 4;
    const std::string larger = settings.overlay.to_text();
    menu.start_join(settings);
    menu.take_out(settings, {300, 200, 60, 20}, {0, 0, 640, 360});
    check(!menu.joining() && menu.carrying() && menu.part() == OverlayPart::kTime
              && settings.overlay.leader(OverlayPart::kTime) == OverlayPart::kTime
              && settings.overlay.item(OverlayPart::kTime).pinned
              && settings.overlay.item(OverlayPart::kTime).size == 4,
          "a part leaves its box in the same size, and is carried at once");
    menu.back(settings);
    check(settings.overlay.to_text() == larger && joined != larger, "B puts it back");

    // The message has a place of its own.
    settings.overlay.from_text("score8 lives8/");
    check(settings.overlay.item(OverlayPart::kMessage).place == Place::kBottomMiddle,
          "messages are on in settings that do not know them");
    settings.overlay.set_place(OverlayPart::kMessage, Place::kTopLeft);
    settings.overlay.item(OverlayPart::kMessage).size = 2;
    OverlayLayout again;
    again.from_text(settings.overlay.to_text());
    check(again.item(OverlayPart::kMessage).place == Place::kTopLeft
              && again.item(OverlayPart::kMessage).size == 2, "its place is saved");
    settings.overlay.join(OverlayPart::kMessage, OverlayPart::kScore, Join::kBelow);
    settings.overlay.join(OverlayPart::kScore, OverlayPart::kMessage, Join::kBelow);
    check(settings.overlay.to_text() == again.to_text(), "it joins no other box");
    settings.overlay.from_text(kLayouts[1].text);
    settings.overlay.item(OverlayPart::kMessage) = again.item(OverlayPart::kMessage);
    menu.open();
    select(menu, settings, MenuItem::kOverlay);
    menu.activate(settings);
    select(menu, settings, MenuItem::kLayout);
    check(menu.value(settings, MenuItem::kLayout) == kLayouts[1].name, "it is not a part of a preset");
    menu.adjust(settings, 1);
    check(settings.overlay.item(OverlayPart::kMessage).size == 2, "which leave it as it is");
    settings.overlay.item(OverlayPart::kMessage) = OverlayLayout().item(OverlayPart::kMessage);
    settings.overlay.from_text("score1 time1/ lives3 fps3+");
    settings.overlay.join(OverlayPart::kFps, OverlayPart::kTime, Join::kBeside);
    check(settings.overlay.to_text().rfind("score1 time1/ lives1+ fps1+ ", 0) == 0,
          "a box joins with all of its parts");
    settings.overlay.from_text("");
    settings.status_line = StatusLine::kShown;
    for (const NamedLayout& layout : kLayouts) {
        (void)layout;
        menu.open();
        select(menu, settings, MenuItem::kOverlay);
        menu.activate(settings);
        select(menu, settings, MenuItem::kLayout);
        if (menu.value(settings, MenuItem::kLayout) != "STATUS LINE") {
            menu.adjust(settings, 1);
        }
    }
    check(settings.status_line == StatusLine::kCovered, "the preset for the panel turns it on");
    settings.overlay.from_text("");
    settings.status_line = StatusLine::kCutOff;
    settings.status_before = 0;
    while (menu.value(settings, MenuItem::kLayout) != "STATUS LINE") {
        menu.adjust(settings, 1);
    }
    check(settings.status_line == StatusLine::kCovered, "the panel instead of the cut off line");
    menu.adjust(settings, 1);
    check(settings.status_line == StatusLine::kCutOff, "the next preset gives it back");
    settings.overlay.from_text("score6");
    select(menu, settings, MenuItem::kScore);
    menu.adjust(settings, 1);
    check(settings.overlay.item(OverlayPart::kScore).place == Place::kStatusLeft
              && settings.status_line == StatusLine::kCovered, "a part there turns the panel on");
    menu.adjust(settings, -1);
    check(settings.status_line == StatusLine::kCutOff, "and off when it leaves");

    // A box that loses its first part stays where it is.
    settings.overlay.from_text("score1h40v8s3 time1/ lives1");
    settings.overlay.set_place(OverlayPart::kScore, Place::kOff);
    check(settings.overlay.to_text().find("time1h40v8s3") != std::string::npos,
          "the next part takes over the box");
    settings.overlay.from_text("score1 time1/ lives2");
    settings.overlay.set_place(OverlayPart::kScore, Place::kTopMiddle);
    check(settings.overlay.leader(OverlayPart::kTime) == OverlayPart::kScore
              && settings.overlay.leader(OverlayPart::kLives) == OverlayPart::kLives,
          "a box goes to another place as a whole");
    settings.overlay.from_text("score3x-20y12");
    check(settings.overlay.to_text().rfind("score3h-28v20 ", 0) == 0, "from version 1.0");
    settings.overlay.from_text("");
    check_page();

    settings.turn = Turn::kRight;
    settings.has_hd_pack = settings.has_custom_sprites = true;
    settings.main_color = 6;
    menu.open();
    select(menu, settings, MenuItem::kVideo);
    menu.activate(settings);
    check_page();
    menu.open();
    select(menu, settings, MenuItem::kOptions);
    menu.activate(settings);
    select(menu, settings, MenuItem::kLook);
    menu.activate(settings);
    check(menu.value(settings, MenuItem::kTheme) == "YOUR OWN", "colors that no theme has");
    check_page();
    select(menu, settings, MenuItem::kTheme);
    menu.adjust(settings, 1);
    check(menu.value(settings, MenuItem::kTheme) == kThemes[0].name
              && settings.main_color == kThemes[0].main, "the next theme sets both colors");
    const std::string long_name = "A VERY LONG FILE NAME WITH THE GAME AND THE COMPOSER.NSF";
    settings.music_files = std::make_shared<const MusicLibrary>(
        make_nsf(long_name, 255, 200), std::vector<std::string>{long_name});
    for (int track = 0; track < kTrackCount; ++track) {
        settings.music[static_cast<std::size_t>(track)] =
            MusicChoice{long_name, 200};
        open_music_page();
        menu.set_track(settings, track);
        check_page();
    }
}

void test_settings_text() {
    using namespace recca::platform;
    Settings changed;
    changed.scaling = Scaling::kStretch;
    changed.filter = Filter::kSharp;
    changed.look = {50, Dots::kSlots, 2, true};
    changed.smoothed_tiles = true;
    changed.channels = {recca::StereoMix::kPins, true, true, true};
    changed.stage = {recca::OutputStage::kNes, 2, 3};
    changed.jukebox = {JukeboxShow::kRecordings, JukeboxOrder::kShuffle};
    changed.status_line = StatusLine::kCovered;
    changed.logging = false;
    changed.volume = 3;
    changed.boot.mode = StartMode::kZankiAttack;
    changed.boot.stage = 12;
    changed.show_intro = false;
    changed.show_logo = true;
    changed.open_last_mode = true;
    changed.music_volume = 0;
    changed.effects_volume = 9;
    changed.boot.time_limit = 44;
    changed.no_slowdown = false;
    changed.infinite_lives = true;
    changed.boot.boss = kBossCount;
    changed.enemy_00 = true;
    changed.palette = "My File";
    changed.music[0] = MusicChoice{"A = b (1).nsf", 12};
    changed.music[kTrackCount - 1] = MusicChoice{"song.mp3", 1};
    changed.swap = {3, 11};
    changed.background = "My = picture.png";
    changed.overlay.from_text("score3h-12v8s2 high_score3+ fps6 buttons9 time3/");
    changed.own_overlay.from_text("time1x-5");
    changed.overlay_font = 2;
    changed.pad_map[static_cast<std::size_t>(PadButton::kZR)] = PadAction::kBoth;
    changed.music_rules = {RandomMusic::kFolder, "Games/NES = 1/", true};
    changed.music[1] = MusicChoice{"Games/", 0};
    changed.overlay_look = {BoxStyle::kOpaque, BoxShape::kCut, 5, 3, 1, 2, 3, kOverlayColorCount};
    changed.overlay_beside = true;
    changed.overlay_grid = 3;
    changed.status_before = 2;
    changed.picture_side = Side::kRight;
    changed.picture_size = 85;
    changed.rumble = Rumble::kStrong;
    changed.hitboxes = true;
    changed.boot.part = 4;
    changed.boot.weapon = 5;
    changed.boot.weapon_level = 3;
    changed.boot.option = 2;
    changed.overlay_size = OverlaySize::kHuge;
    changed.main_color = 5;
    changed.second_color = 4;
    changed.motion = false;
    changed.turn = Turn::kRight;
    changed.turn_controls = true;
    const std::string text = settings_to_text(changed);
    Settings loaded;
    settings_from_text(text, loaded);
    check(settings_to_text(loaded) == text, "settings roundtrip");
    check(loaded.look == changed.look && loaded.overlay == changed.overlay
              && loaded.overlay.item(OverlayPart::kHighScore).joined == Join::kBeside
              && loaded.overlay.item(OverlayPart::kTime).joined == Join::kBelow
              && loaded.overlay.item(OverlayPart::kButtons).place == Place::kStatusRight
              && loaded.overlay.position(OverlayPart::kHighScore) == 2
              && loaded.overlay.item(OverlayPart::kScore).pinned
              && loaded.overlay.item(OverlayPart::kScore).x == -12
              && loaded.overlay.item(OverlayPart::kScore).size == 2
              && loaded.own_overlay == changed.own_overlay
              && loaded.pad_map == changed.pad_map,
          "looks and layouts are saved");
    settings_from_text("volume=99\nmain_color=99\nvolume=-1\nfilter=x\nunknown=1\nmusic_99=1 x\nmusic_3=x\nmusic_3=-1 x\nstart_stage=0\n=\n\n",
                       loaded);
    check(settings_to_text(loaded) == text, "bad settings are ignored");
    settings_from_text("volume=7\r\npalette=GRAY\r\nscaling=0", loaded);
    check(loaded.palette == "GRAY", "palette name without the line end");
    check(loaded.music[1].is_folder() && loaded.music[1].song == 0
              && loaded.music_rules == changed.music_rules, "folders in place of files");
    Settings older;
    settings_from_text("pad_zl=0\npad_zr=3\n", older);
    check(older.pad_map[static_cast<std::size_t>(PadButton::kZL)] == PadAction::kPreviousMusic
              && older.pad_map[static_cast<std::size_t>(PadButton::kZR)] == PadAction::kBoth,
          "ZL of older files gets its new use, a set one stays");
    settings_from_text("version=2\npad_zl=0\n", older);
    check(older.pad_map[static_cast<std::size_t>(PadButton::kZL)] == PadAction::kNone,
          "and can be turned off");
    const auto stick = [](const std::string& saved) {
        Settings read;
        settings_from_text(saved, read);
        return read.pad_map[static_cast<std::size_t>(PadButton::kRightStick)];
    };
    check(stick("version=2\npad_right_stick=0\n") == PadAction::kRewind
              && stick("pad_right_stick=0\n") == PadAction::kRewind,
          "the right stick of older files goes back in time");
    check(stick("version=2\npad_right_stick=0\npad_x=" + std::to_string(static_cast<int>(PadAction::kRewind))
                + "\n") == PadAction::kNone, "but not if another button does");
    check(stick("version=2\npad_right_stick=3\n") == PadAction::kBoth, "or if it does something");
    check(stick("version=3\npad_right_stick=0\n") == PadAction::kNone, "and it can be turned off");
    settings_from_text("hide_status=1\n", loaded);
    check(loaded.status_line == StatusLine::kCutOff, "HIDE STATUS LINE of older files");
    settings_from_text("show_fps=1\n", loaded);
    check(loaded.overlay.item(OverlayPart::kFps).place == Place::kTopLeft, "SHOW FPS of older files");
    check(loaded.volume == 7 && loaded.scaling == Scaling::kInteger,
          "hand-edited settings load");
}

// Whatever the places and texts, no two pills touch and all are inside the screen.
void test_overlay() {
    using namespace recca::platform;
    const std::string long_name = "A SONG WITH A NAME THAT IS TOO LONG FOR ONE THIRD OF THE SCREEN";
    constexpr int kPlaces = static_cast<int>(Place::kCount);
    bool apart = true;
    bool inside = true;
    Canvas canvas;
    for (const bool upright : {false, true}) { // TATE mode
        canvas.begin(upright ? 720 : 1280, upright ? 1280 : 720);
        const Area screen{0.0f, 0.0f, canvas.width(), canvas.height()};
        for (const Font font : {Font::kSmall, Font::kBody, Font::kLarge}) {
            for (int combination = 0; combination < kPlaces * kPlaces * kPlaces; ++combination) {
                Pill controller{static_cast<Place>(combination / kPlaces / kPlaces)};
                controller.buttons = 0;
                Pill score{static_cast<Place>(combination / kPlaces % kPlaces), "SCORE",
                           "0123456"};
                score.marks = 2;
                const std::vector<Pill> pills{
                    {static_cast<Place>(combination % kPlaces), "", long_name}, score,
                    controller};
                std::vector<Area> areas;
                for (const PlacedBox& box : place_pills(canvas, screen, font, pills).boxes) {
                    const Area& area = box.area;
                    inside = inside && area.x >= 4.0f && area.y >= 4.0f
                        && area.x + area.width <= screen.width - 4.0f
                        && area.y + area.height <= screen.height - 4.0f;
                    for (const Area& other : areas) {
                        apart = apart && (area.x > other.x + other.width + 1.0f
                                          || other.x > area.x + area.width + 1.0f
                                          || area.y > other.y + other.height + 1.0f
                                          || other.y > area.y + area.height + 1.0f);
                    }
                    areas.push_back(area);
                }
            }
        }
    }
    check(apart, "overlay pills never touch");
    check(inside, "overlay pills keep away from the edge");

    // Joined parts share a box as long as there is room.
    canvas.begin(1280, 720);
    const Area wide{0.0f, 0.0f, canvas.width(), canvas.height()};
    std::vector<Pill> line{{Place::kBottomMiddle, "SCORE", "0123456"},
                           {Place::kBottomMiddle, "TIME", "00:00:00", "", Join::kBeside},
                           {Place::kBottomLeft, "FPS", "60"}};
    check(place_pills(canvas, wide, Font::kSmall, line).boxes.size() == 2u, "one box for two");
    line[1].joined = Join::kNo;
    check(place_pills(canvas, wide, Font::kSmall, line).boxes.size() == 3u, "a box for each");
    line[1].joined = Join::kBeside;
    check(place_pills(canvas, {0.0f, 0.0f, 150.0f, 360.0f}, Font::kSmall, line).boxes.size()
              == 3u, "no room for two in a box");
    const Placement row = place_pills(canvas, wide, Font::kSmall, line);
    line[1].joined = Join::kBelow;
    const Placement stack = place_pills(canvas, wide, Font::kSmall, line);
    check(stack.boxes.size() == 2u, "one box for two rows");
    const Area& two = stack.boxes.back().area;
    const Area& one = row.boxes.back().area;
    const std::vector<PlacedPill>& rows = stack.boxes.back().pills;
    check(two.width < one.width && two.height > one.height && rows[0].middle < rows[1].middle
              && rows[1].middle < two.height && rows[1].x + rows[1].width < two.width,
          "rows are below each other");

    // In the panel over the status line, all on one line, and nothing else gets there.
    const Area panel{160.0f, 312.0f, 320.0f, 48.0f};
    const std::vector<Pill> parts{{Place::kStatusLeft, "SCORE", "0123456"},
                                  {Place::kStatusLeft, "LIVES", "3"},
                                  {Place::kStatusRight, "TIME", "00:00:00"},
                                  {Place::kBottomMiddle, "FPS", "60"},
                                  {Place::kBottomLeft, "SPEED", "2"}};
    const Placement placed = place_pills(canvas, wide, Font::kOverlayTiny, parts, 0, true, &panel);
    bool in_panel = placed.fits;
    for (const PlacedBox& other : placed.boxes) {
        const Area& at = other.area;
        const bool within = at.x >= panel.x && at.x + at.width <= panel.x + panel.width
            && at.y >= panel.y && at.y + at.height <= panel.y + panel.height;
        in_panel = in_panel && within == in_status_line(other.place);
    }
    check(in_panel && placed.boxes.size() == parts.size(), "parts in the status line");
    const std::vector<Pill> many{
        {Place::kStatusLeft, "SCORE", "0123456"}, {Place::kStatusLeft, "HIGH", "0123456"},
        {Place::kStatusMiddle, "TIME", "00:00:00"}, {Place::kStatusMiddle, "ENERGY", "8888888"},
        {Place::kStatusRight, "LIVES", "4"}, {Place::kStatusRight, "SPEED", "2222222"}};
    const Placement full = place_pills(canvas, wide, Font::kOverlayTiny, many, 0, true, &panel);
    bool stays = full.fits && full.boxes.size() == many.size();
    for (const PlacedBox& other : full.boxes) {
        stays = stays && other.area.y >= panel.y
            && other.area.y + other.area.height <= panel.y + panel.height;
    }
    check(stays, "six boxes in the status line");
    check(place_pills(canvas, wide, Font::kOverlayTiny, parts).boxes.front().place
              == Place::kBottomLeft, "without the panel they are at the bottom");

    line[0].pinned = true;
    line[0].x = 5000.0f;
    line[0].y = -40.0f;
    const Placement moved = place_pills(canvas, wide, Font::kSmall, line);
    const Area& box = moved.boxes.front().area;
    check(moved.boxes.front().pinned && box.x + box.width <= wide.width,
          "a moved box stays on the screen");

    // A pinned box stays where it is, whatever happens around it.
    std::vector<Pill> own{{Place::kTopLeft, "TIME", "00:00:00"},
                          {Place::kTopLeft, "BOSS", "40"},
                          {Place::kTopLeft, "HP", "9", "", Join::kBeside},
                          {Place::kTopRight, "SCORE", "0123456"}};
    own[1].pinned = own[3].pinned = true;
    own[1].x = 8.0f;
    own[1].y = 8.0f;
    own[3].x = -10.0f;
    own[3].y = 30.0f;
    const auto area_of = [](const Placement& in, std::size_t leader) {
        const auto found = std::find_if(in.boxes.begin(), in.boxes.end(),
                                        [leader](const PlacedBox& b) { return b.leader == leader; });
        return found == in.boxes.end() ? Area{} : found->area;
    };
    const Placement usual = place_pills(canvas, wide, Font::kSmall, own);
    const Area game_area{128.0f, 0.0f, 384.0f, 360.0f};
    for (const Placement& other :
         {place_pills(canvas, wide, Font::kSmall, own, 2, true, &panel),
          place_beside(canvas, wide, game_area, Font::kSmall, own, 0, true)}) {
        check(area_of(other, 1).x == 8.0f && area_of(other, 1).y == 8.0f
                  && area_of(other, 1).width == area_of(usual, 1).width
                  && area_of(other, 3).x == area_of(usual, 3).x
                  && area_of(other, 3).y == 30.0f, "a pinned box does not move or shrink");
    }
    check(area_of(usual, 0).y >= 8.0f + area_of(usual, 1).height, "the others make room");
    own[3].value = "12";
    const Area less = area_of(place_pills(canvas, wide, Font::kSmall, own), 3);
    check(std::fabs(less.x + less.width - 630.0f) < 0.01f, "it grows away from its side");
    own[1].value.clear();
    const Placement gone = place_pills(canvas, wide, Font::kSmall, own);
    check(area_of(gone, 1).x == 8.0f && gone.boxes.size() == 3u,
          "parts stay in their box when its first one is hidden");

    // Beside the game: nothing overlaps it, whatever its side.
    std::vector<Pill> all;
    for (int place = 1; place <= 6; ++place) {
        all.push_back({static_cast<Place>(place), "SCORE", "0123456"});
        all.push_back({static_cast<Place>(place), "TIME", "00:00:00", "", Join::kBeside});
    }
    for (const float left : {0.0f, 128.0f, 256.0f}) {
        const Area game{left, 0.0f, 384.0f, 360.0f};
        const Placement beside =
            place_beside(canvas, wide, game, Font::kOverlayTiny, all, 0, false);
        bool clear = beside.fits;
        std::size_t shown = 0;
        for (const PlacedBox& other : beside.boxes) {
            const Area& at = other.area;
            clear = clear && (at.x + at.width <= game.x || at.x >= game.x + game.width);
            shown += other.pills.size();
        }
        check(clear && shown == all.size(), "boxes beside the game");
    }
    check(place_beside(canvas, wide, wide, Font::kOverlayTiny, all).boxes.size()
              == place_pills(canvas, wide, Font::kOverlayTiny, all).boxes.size(),
          "without room they stay on the game");

    const auto machine = std::make_unique<recca::Machine>();
    BossHealth boss;
    boss.update(*machine);
    check(!boss.fighting(), "no boss");
    machine->ram[recca::game::kEnemyFlags] = 0x80u;
    machine->ram[recca::game::kEnemyType] = 0x60u;
    machine->ram[recca::game::kEnemyHp] = 0x80u;
    boss.update(*machine);
    check(boss.fighting() && boss.level() == 1.0f && std::string(boss.name()) == "GUNSHIP",
          "a boss that cannot be hit yet");
    machine->ram[recca::game::kEnemyHp] = 64u;
    boss.update(*machine);
    machine->ram[recca::game::kEnemyHp] = 16u;
    boss.update(*machine);
    machine->ram[recca::game::kEnemyHp] = 0u; // it hides
    boss.update(*machine);
    check(boss.points() == 16 && boss.level() == 0.25f, "a quarter is left");
    machine->ram[recca::game::kEnemyType] = 0x72u; // explodes
    boss.update(*machine);
    check(!boss.fighting(), "the boss is gone");

    check(score_text(*machine).empty(), "no score before the game has set one");
    for (std::size_t digit = 0; digit < 7u; ++digit) {
        machine->ram[0x78u + digit] = static_cast<recca::u8>(0x20u + digit);
    }
    check(score_text(*machine) == "6543210", "score from the digit tiles");
    std::string speeds;
    for (int step = 0; step < 8; ++step) {
        machine->ram[0x8Du] = static_cast<recca::u8>(step);
        speeds += std::to_string(ship_speed(*machine));
    }
    check(speeds == "01234321", "ship speed goes up and down");
    for (std::size_t digit = 0; digit < 7u; ++digit) {
        machine->ram[0x07F4u + digit] = 0x21u;
        machine->ram[0x00F0u + digit] = 0x29u;
    }
    for (std::size_t digit = 0; digit < 6u; ++digit) {
        machine->ram[0x00F7u + digit] = static_cast<recca::u8>(0x20u + digit);
    }
    check(high_score_text(*machine) == "6543210", "a better score is the new best one");
    machine->ram[0x7Eu] = 0x20u;
    check(high_score_text(*machine) == "1111111", "best score of the normal game");
    machine->ram[0xFDu] = 2u;
    check(high_score_text(*machine) == "9999999", "best score of Score Attack");
    machine->ram[0xFDu] = 4u;
    check(high_score_text(*machine) == "01:23:45", "best time of Time Attack");
    machine->ram[0xFDu] = 6u;
    check(high_score_text(*machine).empty(), "Zanki Attack has no best score");
    machine->ram[0x86u] = 3u;
    check(lives(*machine) == 3, "lives");
    machine->ram[0x86u] = 0xFFu;
    check(lives(*machine) == 0, "no lives after the game");
}

recca::platform::MusicFiles library(std::vector<std::string> files) {
    return std::make_shared<const recca::platform::MusicLibrary>("", std::move(files));
}

void add_game(recca::platform::Jukebox& jukebox) {
    std::vector<std::string> tracks;
    for (int track = 0; track < recca::platform::kTrackCount; ++track) {
        tracks.emplace_back(recca::platform::game_track(track).name);
    }
    jukebox.set_game("RECCA", tracks);
}

// What is heard now, and not what still waits to be heard.
void test_sound_wave() {
    recca::platform::SoundWave wave;
    wave.add(std::vector<float>(2u * 4096u, 0.5f));
    wave.look(0);
    const std::size_t middle = recca::platform::SoundWave::kSamples / 2u;
    check(wave.samples().size() == 2u * middle && wave.samples()[middle] == 0.5f, "the wave of the sound");
    wave.add(std::vector<float>(2u * 4096u, 0.0f));
    wave.look(4096);
    check(wave.samples()[middle - 1u] == 0.5f && wave.samples()[middle] == 0.0f, "now is in the middle");
    wave.look(0);
    check(wave.samples()[middle] == 0.0f, "silence");
    check(recca::platform::music_kind("bytebeat.js") == recca::platform::MusicKind::kNone
              && recca::platform::music_kind("a.bytebeat") == recca::platform::MusicKind::kNone
              && recca::platform::music_kind("bytebeat.txt") == recca::platform::MusicKind::kNone,
          "formulas are no music");
}

// Parts that leave their box, and boxes while values come and go: the text stays as large.
void test_overlay_sizes() {
    using namespace recca::platform;
    Settings settings;
    OptionsMenu menu;
    const auto detach = [&](const char* layout, MenuItem item) {
        settings.overlay.from_text(layout);
        menu.open();
        select(menu, settings, MenuItem::kOverlay);
        menu.activate(settings);
        select(menu, settings, MenuItem::kLives);
        menu.activate(settings);
        select(menu, settings, item);
        menu.adjust(settings, item == MenuItem::kJoin ? -1 : 1);
        return settings.overlay.item(OverlayPart::kLives);
    };
    for (const MenuItem item : {MenuItem::kJoin, MenuItem::kPlace}) {
        const OverlayItem lives = detach("score1h8v8s5 lives1s1+ time1/", item);
        check(lives.size == 5 && lives.joined == Join::kNo
                  && settings.overlay.leader(OverlayPart::kLives) == OverlayPart::kLives,
              "a part that leaves its box is as large as it was there");
        check(settings.overlay.item(OverlayPart::kScore).size == 5, "and so is the box");
        check(detach("score1 lives1s2+", item).size == 0, "the usual size stays the usual one");
    }
    const OverlayItem near = detach("score1h8v8s5 lives1+", MenuItem::kJoin);
    check(near.pinned && near.x == 8 && near.y > 8, "a pinned one stays near its box");

    static Canvas canvas;
    const auto pills = [](const OverlayLayout& layout, bool boss, const char* score) {
        std::vector<Pill> result;
        for (const OverlayItem& item : layout.items()) {
            Pill pill;
            pill.id = static_cast<int>(item.part);
            pill.place = item.place;
            pill.joined = item.joined;
            pill.size = item.size;
            pill.message = item.part == OverlayPart::kMessage;
            pill.label = item.part == OverlayPart::kBoss ? "BOSS" : "ENERGY";
            pill.value = pill.message ? "" : item.part == OverlayPart::kBoss ? (boss ? "40" : "") : score;
            result.push_back(pill);
        }
        return result;
    };
    for (const int height : {720, 1080}) {
        canvas.begin(height * 16 / 9, height);
        for (int number = 1; number < kLayoutCount; ++number) {
            for (int size = 0; size < static_cast<int>(OverlaySize::kCount); ++size) {
                OverlayLayout layout;
                layout.from_text(kLayouts[number].text);
                const auto usual = static_cast<OverlaySize>(size);
                const int step = steady_step(canvas, usual, pills(layout, true, "0012300"), nullptr, nullptr);
                const auto font_of = [&](bool boss, const char* score, OverlayView& view) {
                    canvas.begin(height * 16 / 9, height);
                    view.draw(canvas, Theme(0, 1), usual, {}, pills(layout, boss, score), 0.0f, false,
                              nullptr, nullptr, {}, step);
                    const PlacedBox* const box = view.box_with(static_cast<int>(OverlayPart::kScore));
                    return box == nullptr ? Font::kCount : box->font;
                };
                OverlayView quiet;
                OverlayView fight;
                const Font font = font_of(false, "1111111", quiet);
                check(font != Font::kCount && font == font_of(true, "9888888", fight),
                      "a boss or other numbers do not change the size");

                // Detached, after the sizes were kept
                keep_sizes(layout, quiet, usual);
                const OverlayLayout before_that = layout;
                for (const OverlayItem& item : before_that.items()) {
                    if (layout.leader(item.part) != item.part && item.place != Place::kOff) {
                        layout.set_joined(item.part, Join::kNo);
                    }
                }
                OverlayView apart;
                canvas.begin(height * 16 / 9, height);
                apart.draw(canvas, Theme(0, 1), usual, {}, pills(layout, false, "1111111"), 0.0f, false,
                           nullptr);
                for (const PlacedBox& box : apart.boxes()) {
                    const PlacedBox* const before = quiet.box_with(apart.id_of(box.leader));
                    check(before != nullptr && box.font <= before->font, "nothing gets larger when it is detached");
                }

                // The real size in the menu
                const Area space{352.0f, 230.0f, 240.0f, 60.0f};
                const std::vector<Pill> shown = pills(layout, false, "1111111");
                for (const PlacedBox& box : apart.boxes()) {
                    const PlacedBox real = real_size_box(canvas, space, shown, box, apart.id_of(box.leader));
                    check(real.font == box.font && real.area.height == box.area.height
                              && (box.area.width > space.width || real.area.width == box.area.width)
                              && real.area.x >= space.x - 0.01f, "the real size is the size in the game");
                }
            }
        }
    }
}

// The manual: its pages, and what is drawn while one turns.
void test_booklet() {
    using namespace recca::platform;
    for (int number = 0; number < Booklet::kPages; ++number) {
        recca::Image picture;
        const ManualPage& page = manual_page(number);
        check(recca::load_picture(page.data, page.size, picture) && picture.width == 922
                  && picture.height == 1400, "a page of the manual");
    }
    Booklet book;
    const Area space{0.0f, 0.0f, 1920.0f, 1000.0f};
    book.open();
    book.turn(-1);
    check(book.target() == 0 && book.place() == "COVER", "nothing before the cover");
    const auto pages = [&] {
        std::vector<int> result;
        for (const Booklet::Mesh& mesh : book.draw(space, 1.0f)) {
            check(!mesh.triangles.empty() && mesh.triangles.size() % 3u == 0u, "whole triangles");
            if (mesh.page >= 0) {
                result.push_back(mesh.page);
            }
        }
        return result;
    };
    check(pages() == std::vector<int>{0}, "the cover alone");
    book.turn(1);
    for (int frame = 0; frame < 120 && book.position() < 1.0f; ++frame) {
        book.advance(1.0f / 60.0f, true);
        (void)pages();
    }
    check(book.position() == 1.0f && pages() == (std::vector<int>{1, 2}), "two pages side by side");
    book.turn(1);
    book.advance(0.24f, true);
    const std::vector<int> turning = pages();
    check(turning.size() >= 3u && turning[0] == 1 && turning[1] == 4, "the next ones show under it");
    for (int i = 0; i < 9; ++i) {
        book.turn(1);
    }
    book.advance(0.0f, false);
    check(book.position() == 6.0f && pages() == std::vector<int>{11} && book.place() == "BACK",
          "without motion it is at the back at once");
    book.toggle_zoom();
    book.advance(0.0f, false);
    float highest = 0.0f;
    for (const Booklet::Mesh& mesh : book.draw(space, 1.0f)) {
        for (const Canvas::Vertex& vertex : mesh.triangles) {
            highest = std::max(highest, vertex.y);
        }
    }
    check(highest > 1500.0f, "a page can be large");

    Settings settings;
    OptionsMenu menu;
    menu.open();
    select(menu, settings, MenuItem::kOptions);
    menu.activate(settings);
    select(menu, settings, MenuItem::kManual);
    menu.activate(settings);
    check(menu.page() == MenuPage::kManual, "the manual opens");
    menu.back(settings);
    check(menu.page() == MenuPage::kOptions && menu.selected_item(settings) == MenuItem::kManual,
          "and closes where it was opened");
}

// The jukebox without sound: what plays next, and when.
void test_jukebox() {
    using namespace recca::platform;
    using Focus = Jukebox::Focus;
    Jukebox jukebox;
    JukeboxOptions options;
    options.view = JukeboxView::kTitles;
    add_game(jukebox);
    jukebox.set_files(library({"SONGS.NSF", "ONE.MP3", "TWO.mp3"}));
    jukebox.open(options);
    check(jukebox.rows().size() == 3u + kTrackCount, "every file and the game's tracks");
    const auto name = [&] { return jukebox.current() ? jukebox.current()->name : ""; };
    const auto song = [&] { return jukebox.current()->choice.song; };
    jukebox.move(1);
    jukebox.activate(options);
    check(name() == "SONGS" && song() == 0 && !jukebox.paused(), "A plays the file");
    jukebox.set_number({1, 3}); // what the file says once it is open
    jukebox.activate(options);
    check(name() == "SONGS" && jukebox.paused(), "A again pauses it");
    jukebox.adjust(options, 1);
    check(name() == "SONGS" && song() == 2 && !jukebox.paused(), "forward to the next song");
    jukebox.set_number({2, 3});
    jukebox.adjust(options, -1);
    check(song() == 1, "back");
    jukebox.set_number({1, 3});
    jukebox.advance(options, 10.0f, false, false);
    const std::uint32_t starts = jukebox.starts();
    jukebox.adjust(options, -1);
    check(song() == 1 && jukebox.starts() == starts + 1u,
          "back starts a track again that has played for a while");
    jukebox.set_number({3, 3});
    jukebox.advance(options, 153.0f, false, false);
    check(jukebox.gain(options) > 0.1f && jukebox.gain(options) < 0.9f, "chip tunes fade out");
    jukebox.advance(options, 3.0f, false, false);
    check(name() == "TWO", "after the last song the next file plays");
    jukebox.adjust(options, -1);
    check(name() == "SONGS", "and back to the file before");

    while (jukebox.focus() != Focus::kShow) {
        check(jukebox.focus() != Focus::kFind, "no search without a keyboard");
        jukebox.move(-1);
    }
    jukebox.adjust(options, 1);
    check(options.show == JukeboxShow::kChipTunes && jukebox.rows().size() == 1u,
          "only chip tunes");
    jukebox.adjust(options, 1);
    check(options.show == JukeboxShow::kRecordings && jukebox.rows().size() == 2u, "only MP3 files");
    jukebox.move(-1);
    jukebox.adjust(options, 1);
    check(jukebox.focus() == Focus::kButtons && jukebox.button() == Jukebox::kForwardButton,
          "the buttons");
    jukebox.activate(options);
    check(name() == "ONE", "forward stays within the list");
    jukebox.advance(options, 400.0f, true, false);
    check(name() == "ONE", "an MP3 plays to its end");
    jukebox.advance(options, 0.02f, true, true);
    check(name() == "TWO", "and then the next one plays");
    options.order = JukeboxOrder::kRepeatOne;
    jukebox.advance(options, 5.0f, false, false);
    jukebox.advance(options, 0.02f, false, true);
    check(name() == "TWO" && jukebox.seconds() == 0.0f, "repeat one");
    options.order = JukeboxOrder::kShuffle;
    for (int i = 0; i < 20; ++i) {
        const std::string before = name();
        jukebox.skip(options, 1);
        check(name() != before, "shuffle never repeats a track at once");
    }
    options.order = JukeboxOrder::kList;
    for (int i = 0; i < 5; ++i) { // files that cannot be played
        jukebox.advance(options, 0.02f, true, true);
    }
    check(jukebox.current() == nullptr, "a list of broken files comes to an end");
}

void test_jukebox_folders() {
    using namespace recca::platform;
    using Type = Jukebox::Row::Type;
    Jukebox jukebox;
    jukebox.set_can_find(true);
    add_game(jukebox);
    JukeboxOptions options;
    jukebox.open(options);
    check(!jukebox.ready() && jukebox.rows().size() == kTrackCount,
          "the game's tracks are there before the folder is read");
    jukebox.set_files(library({"b/two.nsf", "loose.mp3", "a/deep/three.mp3", "a/one.nsf",
                               "A-side/x.nsf", "a/zebra.nsf", "a/apple.mp3"}));
    jukebox.open(options);
    const auto names = [&] {
        std::string all;
        for (const Jukebox::Row& row : jukebox.rows()) {
            all += jukebox.row_name(row) + "|";
        }
        return all;
    };
    const auto go_to = [&](const std::string& name) {
        while (jukebox.cursor() > 0u) {
            jukebox.move(-1);
        }
        while (jukebox.row_name(jukebox.rows()[jukebox.cursor()]) != name) {
            const std::size_t before = jukebox.cursor();
            jukebox.move(1);
            if (jukebox.cursor() == before) {
                check(false, "no such row");
                return;
            }
        }
    };
    check(names() == "RECCA'S OWN MUSIC|a|A-side|b|loose|", "folders first, then files");
    check(jukebox.track_count() == 7u + kTrackCount, "all tracks count");
    check(!jukebox.leave_folder(options), "nothing above the music folder");
    go_to("a");
    check(jukebox.rows()[jukebox.cursor()].count == 4u, "files in a folder and below it");
    jukebox.adjust(options, 1);
    check(jukebox.current()->choice.file == "a/apple.mp3", "right plays a whole folder");
    jukebox.advance(options, 10.0f, false, true);
    check(jukebox.current()->choice.file == "a/deep/three.mp3", "with the folders in it");
    jukebox.activate(options);
    check(names() == "a|deep|apple|one|zebra|", "A opens a folder");
    go_to("deep");
    jukebox.activate(options);
    check(names() == "a/deep|three|", "a folder in a folder");
    check(jukebox.is_current(jukebox.rows()[jukebox.cursor()]), "the cursor is on what plays");
    check(jukebox.leave_folder(options)
              && jukebox.row_name(jukebox.rows()[jukebox.cursor()]) == "deep",
          "B goes back to the folder it was in");
    go_to("one");
    check(jukebox.toggle_favorite(options)
              && jukebox.is_favorite(jukebox.rows()[jukebox.cursor()]), "a favorite");
    check(jukebox.leave_folder(options) && !jukebox.leave_folder(options), "back to the top");
    jukebox.find(options, "THREE");
    check(names() == "three|" , "FIND looks in all folders");
    jukebox.find(options, "A/");
    check(jukebox.rows().size() == 4u, "and at their names");
    jukebox.find(options, "");
    options.show = JukeboxShow::kFavorites;
    jukebox.open(options);
    check(names() == "one|", "SHOW FAVORITES");

    // Choosing: a file, the files of a folder, any favorite or the original.
    options = {};
    jukebox.stop();
    jukebox.set_picking(Jukebox::Picking::kMusic);
    jukebox.open(options);
    check(names() == "THE GAME'S OWN MUSIC|ANY FAVORITE|ANY FILE OF THE MUSIC FOLDER|"
                     "a|A-side|b|loose|", "what can be chosen");
    MusicChoice choice{"old", 3};
    while (jukebox.cursor() > 0u) {
        jukebox.move(-1);
    }
    check(jukebox.pick(choice) && choice.file.empty(), "the original");
    jukebox.move(1);
    check(jukebox.pick(choice) && choice.is_favorites(), "the favorites");
    jukebox.move(1);
    check(jukebox.pick(choice) && choice.file == "/", "the music folder");
    go_to("a");
    check(!jukebox.pick(choice), "A opens a folder");
    jukebox.activate(options);
    go_to("ANY FILE IN THIS FOLDER");
    check(jukebox.pick(choice) && choice.file == "a/" && choice.is_folder(), "a folder");
    go_to("one");
    check(jukebox.pick(choice) && choice.file == "a/one.nsf" && choice.song == 0, "a file");
    jukebox.adjust(options, 1);
    jukebox.set_number({4, 9});
    check(jukebox.pick(choice) && choice.song == 4, "with the song that was found by listening");
    jukebox.adjust(options, -1);
    check(jukebox.current() == nullptr, "left stops it");
    jukebox.set_picking(Jukebox::Picking::kFolder);
    jukebox.open(options);
    go_to("one");
    check(jukebox.pick(choice) && choice.file == "a/", "a file stands for its folder");
    jukebox.set_picking(Jukebox::Picking::kNo);
    (void)jukebox.leave_folder(options);

    // A long list is divided by letters.
    std::vector<std::string> many{"7th.nsf", "_x.nsf"};
    for (int i = 0; i < 300; ++i) {
        many.push_back(std::string(1u, static_cast<char>((i % 2 != 0 ? 'a' : 'A') + i % 3))
                       + std::to_string(i) + ".mp3");
    }
    jukebox.set_files(library(many));
    options = {};
    for (const JukeboxView view : {JukeboxView::kFolders, JukeboxView::kTitles}) {
        options.view = view;
        options.show = JukeboxShow::kRecordings;
        jukebox.open(options);
        check(names() == "A|B|C|", "a letter for each group");
        jukebox.jump(1);
        check(jukebox.cursor() == 1u, "the next letter");
        jukebox.adjust(options, 1);
        check(jukebox.current()->name[0] == 'b' || jukebox.current()->name[0] == 'B',
              "right plays a letter");
        jukebox.stop();
        jukebox.activate(options);
        check(jukebox.rows().size() == 101u && jukebox.rows().front().type == Type::kUp,
              "A opens a letter");
        jukebox.jump_page(1);
        check(jukebox.cursor() == 1u + kJukeboxRows, "a page down");
        for (int page = 0; page < 20; ++page) {
            jukebox.jump_page(1);
        }
        check(jukebox.cursor() == 100u, "to the end");
        jukebox.jump_page(-1);
        check(jukebox.cursor() == 100u - kJukeboxRows, "a page up");
        check(jukebox.leave_folder(options) && jukebox.cursor() == 1u, "B leaves it");
        jukebox.jump(-1);
        check(jukebox.cursor() == 0u, "the letter before");
    }
    options.show = JukeboxShow::kAll;
    jukebox.open(options);
    check(jukebox.row_name(jukebox.rows()[0]) == "#" && jukebox.rows()[0].count == 2u,
          "all other characters share one");

    const std::string path = "/tmp/recca_test_favorites.txt";
    check(save_favorites(path, {"a/one.nsf", "b c.mp3"})
              && load_favorites(path) == std::set<std::string>{"a/one.nsf", "b c.mp3"},
          "favorites are saved");
    std::remove(path.c_str());
}

// A folder with more files than anybody can look through.
void test_large_library() {
    using namespace recca::platform;
    const std::filesystem::path folder =
        std::filesystem::temp_directory_path() / "recca_test_library";
    std::filesystem::remove_all(folder);
    constexpr int kFiles = 25000;
    for (int i = 0; i < kFiles; ++i) {
        const std::filesystem::path place = i % 5 == 0 ? folder / ("Game " + std::to_string(i % 500))
                                                       : folder;
        if (i < 500) {
            std::filesystem::create_directories(place);
        }
        std::FILE* const file = std::fopen(
            (place / (std::string(1u, static_cast<char>('A' + i % 26)) + " track "
                      + std::to_string(i) + (i % 3 == 0 ? ".nsf" : ".mp3"))).c_str(), "wb");
        if (file == nullptr) {
            check(false, "the test files");
            return;
        }
        std::fclose(file);
    }
    const auto start = std::chrono::steady_clock::now();
    const auto milliseconds = [](std::chrono::steady_clock::time_point since) {
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - since)
            .count();
    };
    MusicFiles files;
    {
        MusicScanner scanner(folder.string(), nullptr);
        const double made = milliseconds(start);
        check(made < 50.0, "starting to look does not wait");
        while ((files = scanner.result()) == nullptr) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    std::printf("  %zu music files found in %.0f ms\n", files->files.size(), milliseconds(start));
    check(files->files.size() == kFiles, "every file is found");
    check(files->find("Game 0/A track 0.nsf") >= 0 && files->find("gone.nsf") < 0, "find a file");
    Jukebox jukebox;
    JukeboxOptions options;
    add_game(jukebox);
    jukebox.set_files(files);
    const auto listing = std::chrono::steady_clock::now();
    options.view = JukeboxView::kTitles;
    jukebox.open(options);
    std::printf("  listed in %.1f ms\n", milliseconds(listing));
    check(jukebox.rows().size() == 26u && jukebox.track_count() == kFiles + kTrackCount,
          "one row for each letter");
    {
        MusicScanner scanner(folder.string(), nullptr); // leaves before it is done
    }
    std::filesystem::remove_all(folder);
}

// The masks at the sizes that a console has in handheld mode and on a TV.
void test_screen_look() {
    using namespace recca::platform;
    check(make_screen_mask({}, 960, 720, 256, 240).empty(), "no mask without a look");
    const ScreenLook scanlines{50, Dots::kNone, 0, false};
    check(make_screen_mask(scanlines, 256, 240, 256, 240).empty(), "no room for scanlines");
    for (const auto& size : {std::pair<int, int>{720, 240}, {1080, 240}, {720, 208},
                             {1040, 208}}) {
        const int height = size.first;
        const int lines = size.second;
        const Image mask = make_screen_mask(scanlines, 1024, height, 256, lines);
        // Each eighth of the picture is as bright as the others: no uneven bands.
        std::vector<double> bands(8u);
        for (int y = 0; y < height / 8 * 8; ++y) {
            bands[static_cast<std::size_t>(y / (height / 8))] += mask.pixel(0, y)[0];
        }
        const auto range = std::minmax_element(bands.begin(), bands.end());
        check(*range.second - *range.first < *range.second * 0.01, "even scanlines");
        const float gain = mask_gain(mask);
        check(gain > 1.25f && gain < 1.40f, "scanlines get their light back");
    }
    // A curved picture ends inside its corners, and its middle stays bright.
    const Image tube = make_screen_mask(kLooks[3].look, 1440, 1080, 256, 240);
    check(tube.pixel(0, 0)[1] == 0u && tube.pixel(1439, 1079)[1] == 0u, "dark corners");
    const CurvePoint middle = curve_source(0.0f, 0.0f);
    check(middle.x == 0.0f && middle.y == 0.0f && curve_source(1.0f, 1.0f).x > 1.0f,
          "the edges of a tube bend");
}

// Shapes for a frame and what moves on the menu.
void test_menu_view() {
    using namespace recca::platform;
    Canvas canvas;
    canvas.begin(1920, 1080);
    check(canvas.width() == 640.0f && canvas.height() == 360.0f, "layout of a 16:9 screen");
    canvas.box({10.0f, 10.0f, 50.0f, 20.0f}, 4.0f, Color{255, 0, 0});
    bool near = true;
    for (const Canvas::Vertex& vertex : canvas.vertices()) {
        near = near && vertex.x > 28.0f && vertex.x < 182.0f && vertex.y > 28.0f
            && vertex.y < 92.0f;
    }
    check(near && canvas.vertices().size() % 3u == 0u, "a box is where it should be");
    const std::string fitted = canvas.fit(Font::kBody, "A RATHER LONG TEXT", 60.0f, false);
    check(fitted.size() > 3u && fitted.compare(fitted.size() - 3u, 3u, "...") == 0
              && canvas.text_width(Font::kBody, fitted) <= 60.0f, "long text is shortened");

    Settings settings;
    OptionsMenu menu;
    MenuView view;
    menu.open();
    view.advance(menu, settings, 0.05f);
    check(view.visible(), "the menu opens");
    menu.close();
    view.advance(menu, settings, 0.01f);
    check(view.visible(), "the menu fades out");
    for (int step = 0; step < 10; ++step) {
        view.advance(menu, settings, 0.05f);
    }
    check(!view.visible(), "the menu is gone");
    settings.motion = false;
    menu.open();
    view.advance(menu, settings, 0.0f);
    menu.close();
    view.advance(menu, settings, 0.0f);
    check(!view.visible(), "without motion the menu is gone at once");
}

void test_background_picture() {
    const auto path = std::filesystem::temp_directory_path() / "recca_background_test.png";
    recca::Image image(3, 2);
    for (std::size_t i = 0; i < image.rgba.size(); ++i) {
        image.rgba[i] = static_cast<std::uint8_t>(i * 7u);
    }
    recca::Image loaded;
    check(recca::save_png(path.string(), image) && recca::load_picture(path.string(), loaded)
              && loaded.width == 3 && loaded.height == 2 && loaded.rgba == image.rgba,
          "background PNG loads");
    std::ofstream(path, std::ios::binary) << "not a picture";
    std::string error;
    check(!recca::load_picture(path.string(), loaded, &error) && !error.empty(),
          "other files are refused as a background");
    std::error_code code;
    std::filesystem::remove(path, code);
}

void test_viewport() {
    using namespace recca::platform;
    const auto is = [](const Viewport& view, int x, int y, int width, int height) {
        return view.x == x && view.y == y && view.width == width && view.height == height;
    };
    check(is(compute_viewport(1280, 720, 256, 240, Scaling::kInteger, Aspect::kSquare),
             256, 0, 768, 720), "handheld integer x3");
    check(is(compute_viewport(1920, 1080, 256, 240, Scaling::kInteger, Aspect::kSquare),
             448, 60, 1024, 960), "docked integer x4");
    check(is(compute_viewport(1920, 1080, 256, 240, Scaling::kFit, Aspect::kTv),
             240, 0, 1440, 1080), "docked fit 4:3");
    check(is(compute_viewport(1280, 720, 256, 224, Scaling::kFit, Aspect::kSquare),
             228, 0, 823, 720), "cropped picture fits");
    check(is(compute_viewport(1280, 720, 256, 240, Scaling::kStretch, Aspect::kTv),
             0, 0, 1280, 720), "stretch fills the screen");
    check(is(compute_viewport(128, 120, 256, 240, Scaling::kInteger, Aspect::kSquare),
             0, 0, 128, 120), "integer still fits a tiny window");
    check(is(compute_viewport(1280, 720, 256, 240, Scaling::kInteger, Aspect::kSquare, Side::kLeft),
             0, 0, 768, 720), "at the left");
    check(is(compute_viewport(1280, 720, 256, 240, Scaling::kFit, Aspect::kSquare, Side::kRight, 80),
             1280 - 614, 72, 614, 576), "smaller, at the right");
}

} // namespace

int main() {
    test_image_png();
    test_scaler();
    test_enhanced_off_and_no_flicker();
    test_smoother();
    test_palettes();
    test_hd_pack_and_hd_render();
    test_chr_sheet();
    test_options_menu();
    test_settings_text();
    test_viewport();
    test_overlay();
    test_overlay_sizes();
    test_screen_look();
    test_sound_wave();
    test_booklet();
    test_jukebox();
    test_jukebox_folders();
    test_large_library();
    test_menu_view();
    test_background_picture();
    if (failures != 0) {
        std::fprintf(stderr, "test_enhancements: %d failure(s)\n", failures);
        return 1;
    }
    std::printf("test_enhancements: OK\n");
    return 0;
}
