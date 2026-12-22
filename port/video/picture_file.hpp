#ifndef RECCA_VIDEO_PICTURE_FILE_HPP
#define RECCA_VIDEO_PICTURE_FILE_HPP

#include "video/image.hpp"

#include <cstddef>
#include <cstdint>
#include <string>

namespace recca {

// Load any .png or .jpg file of at most 4096x4096 pixels, for the background.
bool load_picture(const std::string& path, Image& out, std::string* error = nullptr);
// The same for a file in memory.
bool load_picture(const std::uint8_t* data, std::size_t size, Image& out,
                  std::string* error = nullptr);

} // namespace recca

#endif // RECCA_VIDEO_PICTURE_FILE_HPP
