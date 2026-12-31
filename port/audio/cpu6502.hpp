#ifndef RECCA_AUDIO_CPU6502_HPP
#define RECCA_AUDIO_CPU6502_HPP

#include <cstdint>

namespace recca {

// The memory that a Cpu6502 sees.
class CpuBus {
public:
    virtual ~CpuBus() = default;
    virtual std::uint8_t read(std::uint16_t addr) = 0;
    virtual void write(std::uint16_t addr, std::uint8_t value) = 0;
};

// Small 6502 interpreter for NSF music.  The game itself never uses it: its code is
// recompiled.  Decimal mode is missing, like on the NES.  The stable undocumented
// instructions work.
class Cpu6502 {
public:
    explicit Cpu6502(CpuBus& bus) : bus_(bus) {}

    std::uint8_t a = 0;
    std::uint8_t x = 0;
    std::uint8_t y = 0;
    std::uint8_t s = 0xFF;
    std::uint16_t pc = 0;

    // Push a return address, as JSR does, and continue at addr.
    void call(std::uint16_t addr, std::uint16_t return_to);
    // Run one instruction and return its cycles, or 0 if the CPU has stopped.
    unsigned step();

    // What an interrupt has to bring back
    struct Registers {
        std::uint8_t a, x, y, s, flags;
        std::uint16_t pc;
    };
    Registers registers() const { return {a, x, y, s, flags(), pc}; }
    void set_registers(const Registers& from);

private:
    CpuBus& bus_;
    bool carry_ = false;
    bool zero_ = false;
    bool interrupt_off_ = true;
    bool overflow_ = false;
    bool negative_ = false;
    unsigned crossed_ = 0; // 1 if the last indexed address was on another page than its base

    std::uint8_t fetch() { return bus_.read(pc++); }
    std::uint16_t fetch16();
    std::uint16_t read16_zero_page(std::uint8_t addr);
    void push(std::uint8_t value);
    std::uint8_t pull();
    std::uint8_t flags() const;
    void set_flags(std::uint8_t value);
    std::uint8_t set_nz(std::uint8_t value);
    void compare(std::uint8_t reg, std::uint8_t value);
    void add(std::uint8_t value);
    std::uint8_t shift(unsigned operation, std::uint8_t value);
    void alu(unsigned operation, std::uint8_t value);
    std::uint16_t operand_address(unsigned mode, bool index_y);
    unsigned branch(bool taken);
    std::uint16_t indexed(std::uint16_t base, std::uint8_t index);
    unsigned step_control(std::uint8_t opcode);
};

} // namespace recca

#endif // RECCA_AUDIO_CPU6502_HPP
