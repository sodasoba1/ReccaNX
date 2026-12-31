#ifndef RECCA_PLATFORM_UI_ATLAS_HPP
#define RECCA_PLATFORM_UI_ATLAS_HPP

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace recca::platform {

// Five sizes for the menus, then the same for the overlay, which has a font of its own.
enum class Font {
    kTiny, kSmall, kBody, kLarge, kTitle,
    kOverlayTiny, kOverlaySmall, kOverlayMedium, kOverlayLarge, kOverlayHuge,
    kCount
};

// Fonts for the overlay; the first one is the font of the menus.
constexpr const char* kFaceNames[] = {
    "RAJDHANI", "ORBITRON", "RUSSO ONE", "BEBAS NEUE", "PRESS START", "VT323",
    "SILKSCREEN", "AUDIOWIDE", "OXANIUM", "SHARE TECH", "BUNGEE",
};
constexpr int kFaceCount = static_cast<int>(sizeof(kFaceNames) / sizeof(kFaceNames[0]));

// Texture coordinates, 0..1.
struct TextureArea {
    float u0 = 0.0f;
    float v0 = 0.0f;
    float u1 = 0.0f;
    float v1 = 0.0f;
};

// A font file in memory, which has to stay there.
struct FontFile {
    const std::uint8_t* data = nullptr;
    int number = 0; // in a file with several fonts
};

// Everything the menus draw, in one white texture that differs only in opacity: a
// solid spot for shapes, the letters of each font size and the logo.  Built for the
// screen's resolution, so that text stays sharp.
class UiAtlas {
public:
    // Sizes are in screen pixels.
    struct Glyph {
        float advance = 0.0f;
        float x = 0.0f; // from the pen position to the picture
        float y = 0.0f; // from the baseline, down
        float width = 0.0f;
        float height = 0.0f;
        TextureArea area;
    };

    UiAtlas();
    ~UiAtlas();
    UiAtlas(const UiAtlas&) = delete;
    UiAtlas& operator=(const UiAtlas&) = delete;

    // Fonts for letters that the menu's own do not have, such as Japanese.  find runs when
    // a text needs one for the first time.  Call before build().
    void set_more_fonts(std::function<std::vector<FontFile>()> find);
    // Before each picture: makes room if the space for those letters is full.
    void begin_picture();

    // Pixels per unit of the 640x360 layout, and the overlay's font.
    void build(float scale, int overlay_face);
    // Changes with each new texture.
    int version() const { return version_; }
    float scale() const { return scale_; }

    // Draws a letter that it does not have yet.
    const Glyph& glyph(Font font, char32_t character) const;
    // Height of a capital letter in pixels.
    float cap_height(Font font) const { return cap_height_[static_cast<std::size_t>(font)]; }

    TextureArea solid() const { return solid_; }
    TextureArea logo_shape() const { return logo_shape_; }
    TextureArea logo_outline() const { return logo_outline_; } // goes on top of the shape
    static constexpr float kLogoHeight = 46.0f; // in layout units
    float logo_width() const { return logo_width_; }

    int width() const { return width_; }
    int height() const { return height_; }
    const std::vector<std::uint8_t>& rgba() const { return rgba_; }
    // The lines that got new letters since the last call.
    struct Lines {
        int first = 0;
        int end = 0;
    };
    Lines take_new_lines() const;

private:
    // One entry for each character from space to U+00FF, then the extra ones.
    static constexpr std::size_t kGlyphs = 0x100u - 0x20u + 8u;

    float scale_ = 0.0f;
    int overlay_face_ = 0;
    int version_ = 0;
    int width_ = 0;
    int height_ = 0;
    // The letters from other fonts.  Texts ask for them while they are measured and drawn.
    struct MoreLetters;
    std::unique_ptr<MoreLetters> more_;
    mutable std::vector<std::uint8_t> rgba_;
    std::array<std::array<Glyph, kGlyphs>, static_cast<std::size_t>(Font::kCount)> glyphs_{};
    std::array<float, static_cast<std::size_t>(Font::kCount)> cap_height_{};
    TextureArea solid_;
    TextureArea logo_shape_;
    TextureArea logo_outline_;
    float logo_width_ = 0.0f;
};

// The next character of UTF-8 text; broken bytes count as '?'.
char32_t next_character(const std::string& text, std::size_t& position);

} // namespace recca::platform

#endif // RECCA_PLATFORM_UI_ATLAS_HPP
