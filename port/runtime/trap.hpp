#ifndef RECCA_RUNTIME_TRAP_HPP
#define RECCA_RUNTIME_TRAP_HPP

#include <cstdint>

namespace recca {

// Called with the message just before a trap aborts, so that a frontend can
// write it to its log.  nullptr removes the handler.
using TrapHandler = void (*)(const char* message);
void set_trap_handler(TrapHandler handler);

[[noreturn]] void trap_unknown_target(std::uint8_t bank, std::uint16_t pc, std::uint16_t target);
[[noreturn]] void trap_missing_entry(std::uint8_t bank, std::uint16_t pc);

} // namespace recca

#endif // RECCA_RUNTIME_TRAP_HPP
