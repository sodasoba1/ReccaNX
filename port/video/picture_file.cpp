#include "video/picture_file.hpp"

#include <algorithm>
#include <cstddef>

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wconversion"
#pragma GCC diagnostic ignored "-Wsign-conversion"
#pragma GCC diagnostic ignored "-Wold-style-cast"
#pragma GCC diagnostic ignored "-Wuseless-cast"
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#include "third_party/stb/stb_image.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace recca {
namespace {

constexpr int kMaxSide = 4096;

bool fail(std::string* error, const char* reason) {
    if (error != nullptr) {
        *error = reason != nullptr ? reason : "unknown format";
    }
    return false;
}

// Load through a pair of stb_image calls that take the same source.
template <typename Info, typename Load>
bool load_with(Info info, Load load, Image& out, std::string* error) {
    int width = 0;
    int height = 0;
    if (info(&width, &height) == 0) {
        return fail(error, stbi_failure_reason());
    }
    if (width > kMaxSide || height > kMaxSide) {
        return fail(error, "larger than 4096x4096");
    }
    stbi_uc* const pixels = load(&width, &height);
    if (pixels == nullptr) {
        return fail(error, stbi_failure_reason());
    }
    out = Image(width, height);
    std::copy(pixels, pixels + static_cast<std::ptrdiff_t>(width) * height * 4,
              out.rgba.begin());
    stbi_image_free(pixels);
    return true;
}

} // namespace

bool load_picture(const std::string& path, Image& out, std::string* error) {
    int channels = 0;
    return load_with(
        [&](int* width, int* height) {
            return stbi_info(path.c_str(), width, height, &channels);
        },
        [&](int* width, int* height) {
            return stbi_load(path.c_str(), width, height, &channels, 4);
        },
        out, error);
}

bool load_picture(const std::uint8_t* data, std::size_t size, Image& out, std::string* error) {
    int channels = 0;
    const int length = static_cast<int>(size);
    return load_with(
        [&](int* width, int* height) {
            return stbi_info_from_memory(data, length, width, height, &channels);
        },
        [&](int* width, int* height) {
            return stbi_load_from_memory(data, length, width, height, &channels, 4);
        },
        out, error);
}

} // namespace recca
