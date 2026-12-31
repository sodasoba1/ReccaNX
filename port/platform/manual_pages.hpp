#ifndef RECCA_PLATFORM_MANUAL_PAGES_HPP
#define RECCA_PLATFORM_MANUAL_PAGES_HPP

#include <cstddef>

namespace recca::platform {

// The files in port/assets/manual/, written by tools/embed_ui_assets.py.
struct ManualPage {
    const unsigned char* data; // JPEG
    std::size_t size;
};
const ManualPage& manual_page(int number); // from 0

} // namespace recca::platform

#endif // RECCA_PLATFORM_MANUAL_PAGES_HPP
