#ifndef RECCA_PLATFORM_PATHS_HPP
#define RECCA_PLATFORM_PATHS_HPP

#include <string>

namespace recca::platform {

// Join a directory and a file name with exactly one '/'.
std::string join_path(const std::string& directory, const std::string& name);

} // namespace recca::platform

#endif // RECCA_PLATFORM_PATHS_HPP
