// The part of port/runtime/machine.hpp that the game's code uses, with the same layout.
#ifndef RECCA_KIT_MACHINE_HPP
#define RECCA_KIT_MACHINE_HPP

#include "machine_layout.hpp"

#include <cstdint>

namespace recca {

using u8 = std::uint8_t;
using u16 = std::uint16_t;

constexpr u8 kFlagCarry = 0x01u;
constexpr u8 kFlagZero = 0x02u;
constexpr u8 kFlagIrqDisable = 0x04u;
constexpr u8 kFlagDecimal = 0x08u;
constexpr u8 kFlagBreak = 0x10u;
constexpr u8 kFlagUnused = 0x20u;
constexpr u8 kFlagOverflow = 0x40u;
constexpr u8 kFlagNegative = 0x80u;

class Machine {
public:
    u8 a, x, y, sp, p;
    alignas(2) u16 pc;
    u16 insn_pc;
    u8 ram[0x0800];

    u8 peek(u16 addr) const;
    void brk(u16 return_pc);
    void leave_interrupt();

    u8 read(u16 addr) {
        if (addr < 0x2000u) {
            return ram[addr & 0x07FFu];
        }
        return addr >= 0x8000u ? read_prg(addr) : read_io(addr);
    }

    void write(u16 addr, u8 value) {
        if (addr < 0x2000u) {
            ram[addr & 0x07FFu] = value;
            return;
        }
        write_io(addr, value);
    }

    void push(u8 value) {
        ram[0x0100u | static_cast<unsigned>(sp)] = value;
        sp = static_cast<u8>(static_cast<unsigned>(sp) - 1u);
    }

    u8 pull() {
        sp = static_cast<u8>(static_cast<unsigned>(sp) + 1u);
        return ram[0x0100u | static_cast<unsigned>(sp)];
    }

    bool begin_instruction(u16 address) {
        if (frame_ >= frame_limit_ || nmi_pending_ || irq_pending_) {
            if (stop_or_interrupt()) {
                return true;
            }
        }
        insn_pc = address;
        ++instructions_;
        return false;
    }

    void finish_instruction(unsigned cycles) {
        const unsigned total = cycles + extra_cycles_;
        extra_cycles_ = 0;
        audio_pending_ += total;
        frame_cycles_ += total;
        if (frame_cycles_ >= next_line_cycle_) {
            (void)advance_lines();
        }
    }

private:
    u8 gap0_[layout::kPrg - layout::kRam - 0x0800u];
    u8 prg_[0x20000];
    u8 gap1_[layout::kBankSelect - layout::kPrg - 0x20000u];
    u8 bank_select_;
    u8 bank_regs_[8];
    u8 gap2_[layout::kIrqPending - layout::kBankRegs - 8u];
    bool irq_pending_;
    u8 gap3_[layout::kNmiPending - layout::kIrqPending - 1u];
    bool nmi_pending_;
    u8 gap4_[layout::kFrame - layout::kNmiPending - 1u];
    std::uint32_t frame_;
    std::uint32_t frame_cycles_;
    std::uint32_t frame_limit_;
    std::int32_t last_line_;
    unsigned extra_cycles_;
    std::uint64_t instructions_;
    u8 gap5_[layout::kNextLineCycle - layout::kInstructions - 8u];
    std::uint32_t next_line_cycle_;
    std::uint32_t audio_pending_;
    u8 gap6_[layout::kSize - layout::kNextLineCycle - 8u];

    bool stop_or_interrupt();
    bool advance_lines();
    u8 read_io(u16 addr);
    void write_io(u16 addr, u8 value);

    u8 resolve_bank(u16 addr) const {
        const bool swapped = (bank_select_ & 0x40u) != 0u;
        switch (addr >> 13u) {
        case 4:
            return swapped ? 14u : static_cast<u8>(bank_regs_[6] & 0x0Fu);
        case 5:
            return static_cast<u8>(bank_regs_[7] & 0x0Fu);
        case 6:
            return swapped ? static_cast<u8>(bank_regs_[6] & 0x0Fu) : 14u;
        case 7:
            return 15u;
        default:
            return 0u;
        }
    }
    u8 read_prg(u16 addr) const {
        return prg_[(static_cast<unsigned long>(resolve_bank(addr)) << 13u) + (addr & 0x1FFFu)];
    }

    static constexpr bool layout_fits();
    friend struct LayoutCheck;
};

constexpr bool Machine::layout_fits() {
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Winvalid-offsetof"
    return __builtin_offsetof(Machine, pc) == layout::kPc
        && __builtin_offsetof(Machine, ram) == layout::kRam
        && __builtin_offsetof(Machine, prg_) == layout::kPrg
        && __builtin_offsetof(Machine, bank_select_) == layout::kBankSelect
        && __builtin_offsetof(Machine, bank_regs_) == layout::kBankRegs
        && __builtin_offsetof(Machine, irq_pending_) == layout::kIrqPending
        && __builtin_offsetof(Machine, nmi_pending_) == layout::kNmiPending
        && __builtin_offsetof(Machine, frame_) == layout::kFrame
        && __builtin_offsetof(Machine, frame_limit_) == layout::kFrameLimit
        && __builtin_offsetof(Machine, extra_cycles_) == layout::kExtraCycles
        && __builtin_offsetof(Machine, instructions_) == layout::kInstructions
        && __builtin_offsetof(Machine, next_line_cycle_) == layout::kNextLineCycle
        && sizeof(Machine) == layout::kSize;
#pragma GCC diagnostic pop
}

struct LayoutCheck {
    static_assert(Machine::layout_fits());
};

} // namespace recca

#endif // RECCA_KIT_MACHINE_HPP
