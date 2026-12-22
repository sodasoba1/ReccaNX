#ifndef RECCA_VIDEO_CHR_SHEET_HPP
#define RECCA_VIDEO_CHR_SHEET_HPP

#include "video/image.hpp"
#include "video/ppu.hpp"

#include <array>
#include <cstdint>
#include <string>

namespace recca {

// CHR sprite sheet format: 512 x 1024 RGB(A) PNG, 64 tiles across and 128
// tile rows down (= all 128 1 KiB CHR pages, 64 tiles per page).  Pixel
// brightness encodes the 2-bit CHR value: 0 -> 0, 1 -> 85, 2 -> 170, 3 -> 255.
constexpr int kChrSheetWidth = 512;
constexpr int kChrSheetHeight = 1024;
constexpr int kChrSheetTileSize = 8;

using ChrRom = std::array<std::uint8_t, kChrBytes>;

Image export_chr_sheet(const ChrRom& chr);
bool import_chr_sheet(const Image& sheet, ChrRom& chr, std::string* error = nullptr);

bool export_chr_sheet_file(const std::string& path, const ChrRom& chr,
                           std::string* error = nullptr);
bool import_chr_sheet_file(const std::string& path, ChrRom& chr,
                           std::string* error = nullptr);

} // namespace recca

#endif // RECCA_VIDEO_CHR_SHEET_HPP
