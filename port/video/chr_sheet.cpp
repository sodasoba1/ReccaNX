#include "video/chr_sheet.hpp"

#include <algorithm>
#include <memory>

namespace recca {

namespace {

constexpr int kTilesPerPage = 64;
constexpr int kTilesPerRow = kChrSheetWidth / kChrSheetTileSize;

} // namespace

Image export_chr_sheet(const ChrRom& chr) {
    Image sheet(kChrSheetWidth, kChrSheetHeight);
    for (int index = 0; index < 128 * kTilesPerPage; ++index) {
        const int page = index / kTilesPerPage;
        const int tile = index % kTilesPerPage;
        const std::uint8_t* tile_data = &chr[static_cast<std::size_t>(page) * 1024u
                                             + static_cast<std::size_t>(tile) * 16u];
        const int base_x = (index % kTilesPerRow) * kChrSheetTileSize;
        const int base_y = (index / kTilesPerRow) * kChrSheetTileSize;
        for (int py = 0; py < kChrSheetTileSize; ++py) {
            const std::uint8_t low = tile_data[py];
            const std::uint8_t high = tile_data[py + 8];
            for (int px = 0; px < kChrSheetTileSize; ++px) {
                const unsigned bit = 7u - static_cast<unsigned>(px);
                const unsigned value = ((low >> bit) & 1u) | (((high >> bit) & 1u) << 1u);
                const std::uint8_t level = static_cast<std::uint8_t>(value * 85u);
                std::uint8_t* dst = sheet.pixel(base_x + px, base_y + py);
                dst[0] = level;
                dst[1] = level;
                dst[2] = level;
                dst[3] = 255u;
            }
        }
    }
    return sheet;
}

bool import_chr_sheet(const Image& sheet, ChrRom& chr, std::string* error) {
    if (sheet.width != kChrSheetWidth || sheet.height != kChrSheetHeight) {
        if (error != nullptr) {
            *error = "CHR sheet must be 512 x 1024 pixels";
        }
        return false;
    }
    // Heap: ChrRom is 128 KiB and the Switch main thread stack is 1 MiB.
    const auto result = std::make_unique<ChrRom>();
    for (int index = 0; index < 128 * kTilesPerPage; ++index) {
        const int page = index / kTilesPerPage;
        const int tile = index % kTilesPerPage;
        std::uint8_t* tile_data = &(*result)[static_cast<std::size_t>(page) * 1024u
                                          + static_cast<std::size_t>(tile) * 16u];
        const int base_x = (index % kTilesPerRow) * kChrSheetTileSize;
        const int base_y = (index / kTilesPerRow) * kChrSheetTileSize;
        for (int py = 0; py < kChrSheetTileSize; ++py) {
            std::uint8_t low = 0;
            std::uint8_t high = 0;
            for (int px = 0; px < kChrSheetTileSize; ++px) {
                const std::uint8_t* src = sheet.pixel(base_x + px, base_y + py);
                const unsigned brightness = (static_cast<unsigned>(src[0])
                    + static_cast<unsigned>(src[1])
                    + static_cast<unsigned>(src[2]) + 1u) / 3u;
                const unsigned value = std::min(3u, (brightness + 42u) / 85u);
                const unsigned bit = 7u - static_cast<unsigned>(px);
                low = static_cast<std::uint8_t>(low | ((value & 1u) << bit));
                high = static_cast<std::uint8_t>(high | (((value >> 1u) & 1u) << bit));
            }
            tile_data[py] = low;
            tile_data[py + 8] = high;
        }
    }
    chr = *result;
    return true;
}

bool export_chr_sheet_file(const std::string& path, const ChrRom& chr, std::string* error) {
    return save_png(path, export_chr_sheet(chr), error);
}

bool import_chr_sheet_file(const std::string& path, ChrRom& chr, std::string* error) {
    Image sheet;
    if (!load_png(path, sheet, error)) {
        return false;
    }
    return import_chr_sheet(sheet, chr, error);
}

} // namespace recca
