// See port/runtime/trap.hpp.
#ifndef RECCA_KIT_TRAP_HPP
#define RECCA_KIT_TRAP_HPP

#include <cstdint>

namespace recca {

[[noreturn]] void trap_unknown_target(std::uint8_t bank, std::uint16_t pc, std::uint16_t target);

} // namespace recca

#endif // RECCA_KIT_TRAP_HPP
