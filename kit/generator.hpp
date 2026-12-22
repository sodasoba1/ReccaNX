#ifndef RECCA_KIT_GENERATOR_HPP
#define RECCA_KIT_GENERATOR_HPP

#include <cstdint>
#include <string>
#include <vector>

namespace kit {

constexpr std::size_t kPrgSize = 0x20000;

struct SourceFile {
    std::string name;
    std::string text;
    int instructions = 0;
};

// Translate the program in prg to C++: one file per bank that has code, plus game.cpp
// with the entry point that the port calls.  addresses is the text of addresses.txt.
// Throws std::runtime_error when the two do not fit together.
std::vector<SourceFile> generate(const std::vector<std::uint8_t>& prg,
                                 const std::string& addresses);

} // namespace kit

#endif // RECCA_KIT_GENERATOR_HPP
