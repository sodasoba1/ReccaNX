#include "runtime/dispatch.hpp"
#include "runtime/machine.hpp"

#include <cstdint>
#include <cstdio>

namespace {

int check(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "test_recomp_port: %s\n", message);
        return 1;
    }
    return 0;
}

} // namespace

int main() {
    recca::Machine m;
    // The routine that selects a pair of PRG banks.
    m.x = 6;
    m.pc = 0xE5D1u;
    recca::run_block(m);
    int failures = 0;
    failures += check(m.pc == 0xE5D8, "entry block ends at the loop target");
    recca::run_block(m);
    failures += check(m.ram[0x0048] == 0x06, "R6 shadow $48");
    failures += check(m.ram[0x0049] == 0x07, "R7 shadow $49");
    failures += check(m.bank_regs[6] == 0x06, "MMC3 R6");
    failures += check(m.bank_regs[7] == 0x07, "MMC3 R7");
    failures += check(m.pc == 0xE5F1, "loop falls through to the RTS block");

    // Advance to the next block: the block dispatcher starts at RTS.
    return failures == 0 ? 0 : 1;
}
