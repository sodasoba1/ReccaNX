#include "platform/ui_atlas.hpp"

#include "platform/ui_assets.hpp"
#include "video/image.hpp"
#include "video/picture_file.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wconversion"
#pragma GCC diagnostic ignored "-Wold-style-cast"
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "third_party/stb/stb_truetype.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace recca::platform {
namespace {

constexpr float kFontSizes[] = {9.0f, 13.5f, 17.0f, 23.0f, 30.0f}; // in layout units
constexpr char32_t kFirst = 0x20u;
constexpr char32_t kLast = 0xFFu;
constexpr char32_t kExtra[] = {0x2013u, 0x2014u, 0x2018u, 0x2019u, 0x201Cu, 0x201Du, 0x2026u, 0x160u};
constexpr int kTextureWidth = 1024;
constexpr int kGap = 2; // around each picture, so that smoothing does not reach the next

// Fills a texture of fixed width row by row.
class Packer {
public:
    // The top left corner for a picture.
    void place(int width, int height, int& x, int& y) {
        if (x_ + width + kGap > kTextureWidth) {
            y_ += row_height_ + kGap;
            x_ = kGap;
            row_height_ = 0;
        }
        x = x_;
        y = y_;
        x_ += width + kGap;
        row_height_ = std::max(row_height_, height);
        opacity.resize(static_cast<std::size_t>(kTextureWidth)
                       * static_cast<std::size_t>(y_ + row_height_ + kGap));
    }
    std::uint8_t* row(int x, int y) {
        return &opacity[static_cast<std::size_t>(y) * kTextureWidth + static_cast<std::size_t>(x)];
    }

    std::vector<std::uint8_t> opacity;

private:
    int x_ = kGap;
    int y_ = kGap;
    int row_height_ = 0;
};

// The average of the source pixels under one target pixel.
float area_average(const Image& image, std::size_t channel, bool times_opacity, float left,
                   float top, float size) {
    float sum = 0.0f;
    float weight = 0.0f;
    for (int y = static_cast<int>(top); y < std::min(image.height,
             static_cast<int>(std::ceil(top + size))); ++y) {
        const float part_y = std::min(top + size, static_cast<float>(y + 1))
            - std::max(top, static_cast<float>(y));
        for (int x = static_cast<int>(left); x < std::min(image.width,
                 static_cast<int>(std::ceil(left + size))); ++x) {
            const float part = part_y * (std::min(left + size, static_cast<float>(x + 1))
                                         - std::max(left, static_cast<float>(x)));
            const std::uint8_t* const pixel = image.pixel(x, y);
            sum += part * static_cast<float>(pixel[channel])
                * (times_opacity ? static_cast<float>(pixel[3]) / 255.0f : 1.0f);
            weight += part;
        }
    }
    return weight > 0.0f ? sum / weight : 0.0f;
}

} // namespace

void UiAtlas::build(float scale, int overlay_face) {
    if (scale == scale_ && overlay_face == overlay_face_) {
        return;
    }
    scale_ = scale;
    overlay_face_ = overlay_face;
    ++version_;
    Packer packer;
    struct Spot {
        TextureArea* target;
        int x, y, width, height;
    };
    std::vector<Spot> spots;
    const auto reserve = [&](TextureArea& target, int width, int height) {
        int x = 0;
        int y = 0;
        packer.place(width, height, x, y);
        spots.push_back({&target, x, y, width, height});
        return spots.back();
    };

    const Spot solid = reserve(solid_, 4, 4);
    for (int y = 0; y < solid.height; ++y) {
        std::fill_n(packer.row(solid.x, solid.y + y), solid.width, std::uint8_t{255});
    }

    constexpr const unsigned char* kFaces[] = {kFontFile, kOrbitronFile, kRussoFile, kBebasFile,
                                               kPressStartFile, kVt323File, kSilkscreenFile,
                                               kAudiowideFile, kOxaniumFile, kShareTechFile,
                                               kBungeeFile};
    static_assert(std::size(kFaces) == kFaceCount);
    constexpr std::size_t kSizes = std::size(kFontSizes);
    static_assert(static_cast<std::size_t>(Font::kCount) == 2u * kSizes);
    stbtt_fontinfo info{};
    bool usable = stbtt_InitFont(&info, kFontFile, 0) != 0;
    // The overlay uses the menu's letters as long as it has the same font.
    const std::size_t fonts = overlay_face == 0 ? kSizes : 2u * kSizes;
    for (std::size_t font = 0; usable && font < fonts; ++font) {
        if (font == kSizes) {
            usable = stbtt_InitFont(&info, kFaces[std::clamp(overlay_face, 0, kFaceCount - 1)],
                                    0) != 0;
            if (!usable) {
                break;
            }
        }
        float factor = stbtt_ScaleForMappingEmToPixels(
            &info, std::max(kFontSizes[font % kSizes] * scale, 4.0f));
        int x0 = 0;
        int y0 = 0;
        int x1 = 0;
        int y1 = 0;
        stbtt_GetCodepointBox(&info, 'H', &x0, &y0, &x1, &y1);
        if (font >= kSizes && y1 > 0) { // capital letters as high as in the menu's font
            factor = cap_height_[font - kSizes] / static_cast<float>(y1);
        }
        cap_height_[font] = static_cast<float>(y1) * factor;
        float digit_width = 0.0f;
        for (std::size_t index = 0; index < kGlyphs; ++index) {
            const char32_t character = index <= kLast - kFirst
                ? kFirst + static_cast<char32_t>(index) : kExtra[index - (kLast - kFirst + 1u)];
            Glyph& glyph = glyphs_[font][index];
            const int code = static_cast<int>(character);
            int advance = 0;
            int bearing = 0;
            stbtt_GetCodepointHMetrics(&info, code, &advance, &bearing);
            stbtt_GetCodepointBitmapBox(&info, code, factor, factor, &x0, &y0, &x1, &y1);
            glyph = Glyph{};
            glyph.advance = static_cast<float>(advance) * factor;
            glyph.x = static_cast<float>(x0);
            glyph.y = static_cast<float>(y0);
            glyph.width = static_cast<float>(x1 - x0);
            glyph.height = static_cast<float>(y1 - y0);
            if (x1 > x0 && y1 > y0) {
                const Spot spot = reserve(glyph.area, x1 - x0, y1 - y0);
                stbtt_MakeCodepointBitmap(&info, packer.row(spot.x, spot.y), spot.width,
                                          spot.height, kTextureWidth, factor, factor, code);
            }
            if (character >= '0' && character <= '9') {
                digit_width = std::max(digit_width, glyph.advance);
            }
        }
        // All digits get the same width, so that a counter does not wobble.
        for (std::size_t digit = '0' - kFirst; digit <= '9' - kFirst; ++digit) {
            Glyph& glyph = glyphs_[font][digit];
            glyph.x += std::round((digit_width - glyph.advance) / 2.0f);
            glyph.advance = digit_width;
        }
    }

    // The reserved spots keep pointers to the glyphs, so copy after they are filled in.
    const bool shared = fonts == kSizes || !usable;

    Image logo;
    if (load_picture(kLogoFile, kLogoFileSize, logo)) {
        const int height = std::max(static_cast<int>(std::lround(kLogoHeight * scale)), 1);
        const float step = static_cast<float>(logo.height) / static_cast<float>(height);
        const int width = std::max(static_cast<int>(static_cast<float>(logo.width) / step), 1);
        logo_width_ = static_cast<float>(width) / scale;
        for (const bool outline : {false, true}) {
            const Spot spot = reserve(outline ? logo_outline_ : logo_shape_, width, height);
            for (int y = 0; y < height; ++y) {
                for (int x = 0; x < width; ++x) {
                    packer.row(spot.x, spot.y + y)[x] = static_cast<std::uint8_t>(
                        area_average(logo, outline ? 0u : 3u, outline, static_cast<float>(x) * step,
                                     static_cast<float>(y) * step, step) + 0.5f);
                }
            }
        }
    }

    width_ = kTextureWidth;
    height_ = static_cast<int>(packer.opacity.size() / kTextureWidth);
    rgba_.assign(packer.opacity.size() * 4u, 255u);
    for (std::size_t i = 0; i < packer.opacity.size(); ++i) {
        rgba_[i * 4u + 3u] = packer.opacity[i];
    }
    for (const Spot& spot : spots) {
        const float w = static_cast<float>(width_);
        const float h = static_cast<float>(height_);
        *spot.target = {static_cast<float>(spot.x) / w, static_cast<float>(spot.y) / h,
                        static_cast<float>(spot.x + spot.width) / w,
                        static_cast<float>(spot.y + spot.height) / h};
    }
    for (std::size_t font = 0; shared && font < kSizes; ++font) {
        glyphs_[font + kSizes] = glyphs_[font];
        cap_height_[font + kSizes] = cap_height_[font];
    }
    // Shapes use the middle of the solid spot only.
    solid_ = {(solid_.u0 + solid_.u1) / 2.0f, (solid_.v0 + solid_.v1) / 2.0f,
              (solid_.u0 + solid_.u1) / 2.0f, (solid_.v0 + solid_.v1) / 2.0f};
}

const UiAtlas::Glyph& UiAtlas::glyph(Font font, char32_t character) const {
    const auto& glyphs = glyphs_[static_cast<std::size_t>(font)];
    if (character >= kFirst && character <= kLast) {
        return glyphs[character - kFirst];
    }
    const auto* const found = std::find(std::begin(kExtra), std::end(kExtra), character);
    return found == std::end(kExtra)
        ? glyphs['?' - kFirst]
        : glyphs[kLast - kFirst + 1u + static_cast<std::size_t>(found - std::begin(kExtra))];
}

char32_t next_character(const std::string& text, std::size_t& position) {
    const auto byte = [&](std::size_t index) {
        return index < text.size() ? static_cast<unsigned char>(text[index]) : 0u;
    };
    const unsigned first = byte(position++);
    if (first < 0x80u) {
        return first;
    }
    const unsigned more = first >= 0xF0u ? 3u : first >= 0xE0u ? 2u : first >= 0xC0u ? 1u : 0u;
    char32_t result = first & (0x3Fu >> more);
    for (unsigned i = 0; i < more; ++i) {
        const unsigned next = byte(position);
        if ((next & 0xC0u) != 0x80u) {
            return '?';
        }
        ++position;
        result = (result << 6u) | (next & 0x3Fu);
    }
    return more == 0u ? U'?' : result;
}

} // namespace recca::platform
