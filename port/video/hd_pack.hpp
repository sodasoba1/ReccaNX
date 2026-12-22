#ifndef RECCA_VIDEO_HD_PACK_HPP
#define RECCA_VIDEO_HD_PACK_HPP

#include "video/image.hpp"

#include <map>
#include <string>

namespace recca {

enum class HdTileKind : std::uint8_t {
    kBackground = 0,
    kSprite = 1,
};

struct HdTileKey {
    HdTileKind kind = HdTileKind::kBackground;
    unsigned page = 0;     // CHR 1 KiB page, 0..127
    unsigned tile = 0;     // tile within the page, 0..63
    unsigned palette = 0;  // 2-bit palette number, 0..3

    bool operator<(const HdTileKey& other) const {
        if (kind != other.kind) return kind < other.kind;
        if (page != other.page) return page < other.page;
        if (tile != other.tile) return tile < other.tile;
        return palette < other.palette;
    }
};

// An HD replacement pack loaded from a directory containing hires.txt.
// Manifest lines: <kind>:<page-hex>:<tile-hex>:<palette-hex>=<png-path>
// where kind is "bg" or "spr".  All images must be square, a multiple of 8
// pixels in each direction, and use the same size (the pack scale).
struct HdPack {
    int scale = 1;
    std::string directory;
    std::map<HdTileKey, Image> tiles;

    const Image* find(HdTileKind kind, unsigned page, unsigned tile,
                      unsigned palette) const;
};

bool load_hd_pack(const std::string& directory, HdPack& pack,
                  std::string* error = nullptr);

} // namespace recca

#endif // RECCA_VIDEO_HD_PACK_HPP
