#include "audio/cpu6502.hpp"

namespace recca {
namespace {

using u8 = std::uint8_t;
using u16 = std::uint16_t;

// Addressing modes: bits 2-4 of most opcodes.
enum Mode : unsigned {
    kIndexedIndirect = 0, // (zp,X)
    kZeroPage = 1,
    kImmediate = 2,
    kAbsolute = 3,
    kIndirectIndexed = 4, // (zp),Y
    kZeroPageX = 5,
    kAbsoluteY = 6,
    kAbsoluteX = 7,
};

constexpr unsigned kReadCycles[8] = {6, 3, 2, 4, 5, 4, 4, 4};
constexpr unsigned kWriteCycles[8] = {6, 3, 2, 4, 6, 4, 5, 5};
constexpr unsigned kModifyCycles[8] = {8, 5, 2, 6, 8, 6, 7, 7};

} // namespace

u16 Cpu6502::fetch16() {
    const u8 low = fetch();
    return static_cast<u16>(low | (fetch() << 8u));
}

u16 Cpu6502::read16_zero_page(u8 addr) {
    const u8 low = bus_.read(addr);
    return static_cast<u16>(low | (bus_.read(static_cast<u8>(addr + 1u)) << 8u));
}

void Cpu6502::push(u8 value) {
    bus_.write(static_cast<u16>(0x0100u + s), value);
    --s;
}

u8 Cpu6502::pull() {
    ++s;
    return bus_.read(static_cast<u16>(0x0100u + s));
}

u8 Cpu6502::flags() const {
    return static_cast<u8>((negative_ ? 0x80u : 0u) | (overflow_ ? 0x40u : 0u) | 0x30u
                           | (interrupt_off_ ? 0x04u : 0u) | (zero_ ? 0x02u : 0u)
                           | (carry_ ? 0x01u : 0u));
}

void Cpu6502::set_flags(u8 value) {
    negative_ = (value & 0x80u) != 0u;
    overflow_ = (value & 0x40u) != 0u;
    interrupt_off_ = (value & 0x04u) != 0u;
    zero_ = (value & 0x02u) != 0u;
    carry_ = (value & 0x01u) != 0u;
}

u8 Cpu6502::set_nz(u8 value) {
    zero_ = value == 0u;
    negative_ = (value & 0x80u) != 0u;
    return value;
}

void Cpu6502::compare(u8 reg, u8 value) {
    carry_ = reg >= value;
    set_nz(static_cast<u8>(reg - value));
}

void Cpu6502::add(u8 value) {
    const unsigned sum = static_cast<unsigned>(a) + value + (carry_ ? 1u : 0u);
    carry_ = sum > 0xFFu;
    overflow_ = ((a ^ sum) & (value ^ sum) & 0x80u) != 0u;
    a = set_nz(static_cast<u8>(sum));
}

// ASL, ROL, LSR, ROR, (store), (load), DEC, INC: bits 5-7 of the opcode.
u8 Cpu6502::shift(unsigned operation, u8 value) {
    const bool old_carry = carry_;
    switch (operation) {
    case 0u:
    case 1u:
        carry_ = (value & 0x80u) != 0u;
        return set_nz(static_cast<u8>((value << 1u) | (operation == 1u && old_carry ? 1u : 0u)));
    case 2u:
    case 3u:
        carry_ = (value & 0x01u) != 0u;
        return set_nz(
            static_cast<u8>((value >> 1u) | (operation == 3u && old_carry ? 0x80u : 0u)));
    case 6u:
        return set_nz(static_cast<u8>(value - 1u));
    default:
        return set_nz(static_cast<u8>(value + 1u));
    }
}

// ORA, AND, EOR, ADC, (store), LDA, CMP, SBC: bits 5-7 of the opcode.
void Cpu6502::alu(unsigned operation, u8 value) {
    switch (operation) {
    case 0u: a = set_nz(a | value); break;
    case 1u: a = set_nz(a & value); break;
    case 2u: a = set_nz(a ^ value); break;
    case 3u: add(value); break;
    case 5u: a = set_nz(value); break;
    case 6u: compare(a, value); break;
    case 7u: add(static_cast<u8>(~value)); break;
    default: break;
    }
}

void Cpu6502::set_registers(const Registers& from) {
    a = from.a;
    x = from.x;
    y = from.y;
    s = from.s;
    pc = from.pc;
    set_flags(from.flags);
}

u16 Cpu6502::indexed(u16 base, u8 index) {
    const auto addr = static_cast<u16>(base + index);
    crossed_ = ((base ^ addr) & 0xFF00u) != 0u ? 1u : 0u;
    return addr;
}

// index_y: the instructions that work on X use Y as their index.
u16 Cpu6502::operand_address(unsigned mode, bool index_y) {
    crossed_ = 0;
    switch (mode) {
    case kIndexedIndirect:
        return read16_zero_page(static_cast<u8>(fetch() + x));
    case kZeroPage:
        return fetch();
    case kImmediate:
        return pc++;
    case kAbsolute:
        return fetch16();
    case kIndirectIndexed:
        return indexed(read16_zero_page(fetch()), y);
    case kZeroPageX:
        return static_cast<u8>(fetch() + (index_y ? y : x));
    case kAbsoluteY:
        return indexed(fetch16(), y);
    default:
        return indexed(fetch16(), index_y ? y : x);
    }
}

unsigned Cpu6502::branch(bool taken) {
    const u8 offset = fetch();
    if (!taken) {
        return 2;
    }
    const auto target = static_cast<u16>(pc + offset - (offset >= 0x80u ? 0x100u : 0u));
    const bool crossed = ((pc ^ target) & 0xFF00u) != 0u;
    pc = target;
    return crossed ? 4 : 3;
}

void Cpu6502::call(u16 addr, u16 return_to) {
    const u16 pushed = static_cast<u16>(return_to - 1u);
    push(static_cast<u8>(pushed >> 8u));
    push(static_cast<u8>(pushed & 0xFFu));
    pc = addr;
}

// Opcodes whose two low bits are 00, and the one-byte ones ending in A.
unsigned Cpu6502::step_control(u8 opcode) {
    switch (opcode) {
    case 0x10u: return branch(!negative_);
    case 0x30u: return branch(negative_);
    case 0x50u: return branch(!overflow_);
    case 0x70u: return branch(overflow_);
    case 0x90u: return branch(!carry_);
    case 0xB0u: return branch(carry_);
    case 0xD0u: return branch(!zero_);
    case 0xF0u: return branch(zero_);
    case 0x18u: carry_ = false; return 2;
    case 0x38u: carry_ = true; return 2;
    case 0x58u: interrupt_off_ = false; return 2;
    case 0x78u: interrupt_off_ = true; return 2;
    case 0xB8u: overflow_ = false; return 2;
    case 0xD8u:
    case 0xF8u: return 2; // decimal mode does not exist on the NES
    case 0x08u: push(flags()); return 3;
    case 0x28u: set_flags(pull()); return 4;
    case 0x48u: push(a); return 3;
    case 0x68u: a = set_nz(pull()); return 4;
    case 0x88u: y = set_nz(static_cast<u8>(y - 1u)); return 2;
    case 0xC8u: y = set_nz(static_cast<u8>(y + 1u)); return 2;
    case 0xCAu: x = set_nz(static_cast<u8>(x - 1u)); return 2;
    case 0xE8u: x = set_nz(static_cast<u8>(x + 1u)); return 2;
    case 0x8Au: a = set_nz(x); return 2;
    case 0xAAu: x = set_nz(a); return 2;
    case 0x98u: a = set_nz(y); return 2;
    case 0xA8u: y = set_nz(a); return 2;
    case 0x9Au: s = x; return 2;
    case 0xBAu: x = set_nz(s); return 2;
    case 0x20u: {
        const u16 target = fetch16();
        call(target, pc);
        return 6;
    }
    case 0x60u: {
        const u8 low = pull();
        pc = static_cast<u16>((low | (pull() << 8u)) + 1u);
        return 6;
    }
    case 0x40u: {
        set_flags(pull());
        const u8 low = pull();
        pc = static_cast<u16>(low | (pull() << 8u));
        return 6;
    }
    case 0x4Cu: pc = fetch16(); return 3;
    case 0x6Cu: {
        // The original's bug: the high byte comes from the same page.
        const u16 pointer = fetch16();
        const u8 low = bus_.read(pointer);
        const u16 next = static_cast<u16>((pointer & 0xFF00u) | ((pointer + 1u) & 0x00FFu));
        pc = static_cast<u16>(low | (bus_.read(next) << 8u));
        return 5;
    }
    case 0x24u:
    case 0x2Cu: {
        const u8 value = bus_.read(opcode == 0x24u ? fetch() : fetch16());
        zero_ = (a & value) == 0u;
        negative_ = (value & 0x80u) != 0u;
        overflow_ = (value & 0x40u) != 0u;
        return opcode == 0x24u ? 3 : 4;
    }
    default:
        return 0;
    }
}

unsigned Cpu6502::step() {
    const u16 start = pc;
    const u8 opcode = fetch();
    if (const unsigned cycles = step_control(opcode)) {
        return cycles;
    }
    const unsigned group = opcode & 0x03u;
    const unsigned mode = (opcode >> 2u) & 0x07u;
    const unsigned operation = opcode >> 5u;

    if (group == 1u) { // ORA AND EOR ADC STA LDA CMP SBC
        const u16 addr = operand_address(mode, false);
        if (operation == 4u) {
            if (mode != kImmediate) {
                bus_.write(addr, a);
            }
            return kWriteCycles[mode];
        }
        alu(operation, bus_.read(addr));
        return kReadCycles[mode] + crossed_;
    }

    const unsigned short_mode = mode == kIndexedIndirect ? unsigned{kImmediate} : mode;
    if (group == 0u && operation >= 4u && mode != kIndirectIndexed && mode != kAbsoluteY
        && mode != kImmediate) { // STY LDY CPY CPX
        const u16 addr = operand_address(short_mode, false);
        const bool indexed = mode >= kIndirectIndexed;
        if (operation == 4u) {
            if (short_mode != kImmediate && mode != kAbsoluteX) {
                bus_.write(addr, y);
            }
            return kWriteCycles[short_mode];
        }
        const u8 value = bus_.read(addr);
        if (operation == 5u) {
            y = set_nz(value);
        } else if (!indexed) { // otherwise a NOP that reads
            compare(operation == 6u ? y : x, value);
        }
        return kReadCycles[short_mode] + crossed_;
    }

    if (group == 2u) {
        if (mode == kImmediate && operation < 4u) { // on the accumulator
            a = shift(operation, a);
            return 2;
        }
        if (mode == kAbsoluteY || opcode == 0xEAu) {
            return 2; // NOP
        }
        if (mode == kIndirectIndexed || (mode == kIndexedIndirect && operation < 4u)) {
            pc = start;
            return 0; // the CPU locks up
        }
        const bool on_x = operation == 4u || operation == 5u; // STX LDX
        const u16 addr = operand_address(short_mode, on_x);
        if (operation == 5u) {
            x = set_nz(bus_.read(addr));
            return kReadCycles[short_mode] + crossed_;
        }
        if (short_mode == kImmediate) {
            return 2; // NOP with an operand
        }
        if (operation == 4u) {
            if (mode != kAbsoluteX) {
                bus_.write(addr, x);
            }
            return kWriteCycles[short_mode];
        }
        bus_.write(addr, shift(operation, bus_.read(addr)));
        return kModifyCycles[mode];
    }

    if (group == 3u && mode != kImmediate) { // undocumented: two instructions in one
        const bool on_x = operation == 4u || operation == 5u; // SAX LAX
        const u16 addr = operand_address(mode, on_x);
        if (operation == 4u) {
            if (mode == kIndexedIndirect || mode == kZeroPage || mode == kAbsolute
                || mode == kZeroPageX) {
                bus_.write(addr, a & x);
            }
            return kWriteCycles[mode];
        }
        if (operation == 5u) {
            a = x = set_nz(bus_.read(addr));
            return kReadCycles[mode] + crossed_;
        }
        const u8 value = shift(operation, bus_.read(addr));
        bus_.write(addr, value);
        alu(operation, value);
        return kModifyCycles[mode];
    }
    if (opcode == 0xEBu) {
        alu(7u, fetch()); // the same as SBC
        return 2;
    }
    if (group == 0u && opcode != 0x00u) { // undocumented NOPs that read
        (void)operand_address(short_mode, false);
        return kReadCycles[short_mode] + crossed_;
    }
    pc = start;
    return 0; // BRK, or an unstable instruction
}

} // namespace recca
