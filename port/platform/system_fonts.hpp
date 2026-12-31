#ifndef RECCA_PLATFORM_SYSTEM_FONTS_HPP
#define RECCA_PLATFORM_SYSTEM_FONTS_HPP

#include "platform/ui_atlas.hpp"

#include <vector>

namespace recca::platform {

// The fonts of the system for Japanese, Chinese, Korean and other letters that the font of
// the menus does not have, best first.  They stay in memory.
std::vector<FontFile> system_fonts();

} // namespace recca::platform

#endif // RECCA_PLATFORM_SYSTEM_FONTS_HPP
