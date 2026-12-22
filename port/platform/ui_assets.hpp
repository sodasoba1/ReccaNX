#ifndef RECCA_PLATFORM_UI_ASSETS_HPP
#define RECCA_PLATFORM_UI_ASSETS_HPP

#include <cstddef>

namespace recca::platform {

// The files in port/assets/ui/, written by tools/embed_ui_assets.py.
extern const unsigned char kFontFile[]; // TrueType
extern const std::size_t kFontFileSize;
extern const unsigned char kLogoFile[]; // PNG: grey and opacity
extern const std::size_t kLogoFileSize;
// More fonts for the overlay
extern const unsigned char kOrbitronFile[];
extern const std::size_t kOrbitronFileSize;
extern const unsigned char kRussoFile[];
extern const std::size_t kRussoFileSize;
extern const unsigned char kBebasFile[];
extern const std::size_t kBebasFileSize;
extern const unsigned char kPressStartFile[];
extern const std::size_t kPressStartFileSize;

} // namespace recca::platform

#endif // RECCA_PLATFORM_UI_ASSETS_HPP
