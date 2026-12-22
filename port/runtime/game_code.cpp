#include "runtime/game_code.hpp"

#include "runtime/machine_layout.hpp"

#include <cstddef>

namespace recca {

#if defined(__GNUC__)
#pragma GCC diagnostic ignored "-Winvalid-offsetof" // fine for every compiler we use
#endif

void GameCodeAccess::keep() {
    static_assert(offsetof(Machine, a) == 0u && offsetof(Machine, x) == 1u
                  && offsetof(Machine, y) == 2u && offsetof(Machine, sp) == 3u
                  && offsetof(Machine, p) == 4u);
    static_assert(offsetof(Machine, pc) == layout::kPc);
    static_assert(offsetof(Machine, insn_pc) == layout::kPc + 2u);
    static_assert(offsetof(Machine, ram) == layout::kRam);
    static_assert(offsetof(Machine, prg) == layout::kPrg);
    static_assert(offsetof(Machine, bank_select) == layout::kBankSelect);
    static_assert(offsetof(Machine, bank_regs) == layout::kBankRegs);
    static_assert(offsetof(Machine, irq_pending) == layout::kIrqPending);
    static_assert(offsetof(Machine, nmi_pending) == layout::kNmiPending);
    static_assert(offsetof(Machine, frame) == layout::kFrame);
    static_assert(offsetof(Machine, frame_cycles) == layout::kFrame + 4u);
    static_assert(offsetof(Machine, frame_limit) == layout::kFrameLimit);
    static_assert(offsetof(Machine, extra_cycles) == layout::kExtraCycles);
    static_assert(offsetof(Machine, instructions) == layout::kInstructions);
    static_assert(offsetof(Machine, next_line_cycle_) == layout::kNextLineCycle);
    static_assert(offsetof(Machine, audio_pending_) == layout::kNextLineCycle + 4u);
    static_assert(sizeof(Machine) == layout::kSize);
}

} // namespace recca
