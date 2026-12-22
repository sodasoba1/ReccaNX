#include "runtime/trap.hpp"

#include <cstdio>
#include <cstdlib>

namespace recca {
namespace {

TrapHandler trap_handler = nullptr;

[[noreturn]] void fail(const char* kind, std::uint8_t bank, std::uint16_t pc,
                       std::uint16_t target, bool has_target) {
    char message[96];
    if (has_target) {
        std::snprintf(message, sizeof(message),
                      "recomp trap: %s at bank %u pc $%04X target $%04X",
                      kind, static_cast<unsigned>(bank), static_cast<unsigned>(pc),
                      static_cast<unsigned>(target));
    } else {
        std::snprintf(message, sizeof(message), "recomp trap: %s at bank %u pc $%04X",
                      kind, static_cast<unsigned>(bank), static_cast<unsigned>(pc));
    }
    if (trap_handler != nullptr) {
        trap_handler(message);
    } else {
        std::fprintf(stderr, "%s\n", message);
        std::fflush(stderr);
    }
    std::abort();
}

} // namespace

void set_trap_handler(TrapHandler handler) {
    trap_handler = handler;
}

[[noreturn]] void trap_unknown_target(std::uint8_t bank, std::uint16_t pc,
                                      std::uint16_t target) {
    fail("unknown target", bank, pc, target, true);
}

[[noreturn]] void trap_missing_entry(std::uint8_t bank, std::uint16_t pc) {
    fail("missing entry", bank, pc, 0, false);
}

} // namespace recca
