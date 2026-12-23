#include "runtime/dispatch.hpp"

#include "runtime/game_code.hpp"
#include "runtime/game_info.hpp"
#include "runtime/trap.hpp"

namespace recca {

void run_block(Machine& m) {
    if (m.pc == game_info().wait_frame) {
        m.main_code_waits();
    }
    const u16 pc = m.pc;
    const u8 bank = m.resolve_bank(pc);
    if (!recca_game_run(&m, bank, pc)) {
        trap_missing_entry(bank, pc);
    }
}

} // namespace recca
