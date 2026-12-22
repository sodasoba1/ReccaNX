#ifndef RECCA_PLATFORM_SHA256_HPP
#define RECCA_PLATFORM_SHA256_HPP

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace recca::platform {

using Digest = std::array<std::uint8_t, 32>;

// FIPS 180-4 SHA-256.  The port uses it to verify the user's own Recca.nes
// before it reads PRG or CHR data from the file.
Digest sha256(const std::uint8_t* data, std::size_t size);
Digest sha256(const std::vector<std::uint8_t>& data);
std::string hex_digest(const Digest& digest);

} // namespace recca::platform

#endif // RECCA_PLATFORM_SHA256_HPP
