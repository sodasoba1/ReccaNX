#ifndef RECCA_RUNTIME_MACHINE_HPP
#define RECCA_RUNTIME_MACHINE_HPP

#include "audio/apu.hpp"
#include "video/ppu.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

namespace recca {

struct GameCodeAccess;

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

// The console as the game's code sees it: CPU registers, memory, the MMC3 bank switching,
// frame timing and interrupts.  Time is counted in CPU cycles and handled per scanline.
// With record_video the picture chip's state is kept for the renderer, and with
// audio_enabled the sound chip makes samples.  Neither changes what the game does.
class Machine {
public:
    u8 a = 0;
    u8 x = 0;
    u8 y = 0;
    u8 sp = 0xFDu;
    u8 p = 0x24u;
    u16 pc = 0;
    u16 insn_pc = 0;

    std::array<u8, 0x0800> ram{};
    std::array<u8, 0x2000> prg_ram{};
    std::array<u8, 0x20000> prg{};
    std::array<u8, kChrBytes> chr{};

    // MMC3 state.  Registers reset to R6=6, R7=7 (fixed bank 15 at $E000).
    u8 bank_select = 0;
    std::array<u8, 8> bank_regs{0, 2, 4, 5, 6, 7, 0, 1};
    u8 mirroring = 0;
    u8 prg_ram_protect = 0;
    u8 irq_latch = 0;
    u8 irq_counter = 0;
    bool irq_reload = false;
    bool irq_enable = false;
    bool irq_pending = false;

    // PPU register stub used by the headless lockstep model.
    u8 ppuctrl = 0;
    u8 ppumask = 0;
    bool vblank = false;
    bool sprite0 = false;
    bool nmi_pending = false;
    bool in_nmi = false;
    int sprite0_line = 30;

    std::array<u8, 0x100> oam{};
    u8 oam_addr = 0;

    // P3 render-visible PPU state and scanline-stamped frame events.
    VideoState video;
    VideoFrame video_frame;
    bool record_video = false;

    // P4 APU synthesizer.  It is clocked only when audio_enabled is true so
    // the default P2 lockstep path keeps its original timing and $4015 read
    // value; --audio enables both synthesis and the real $4015 status read.
    Apu apu;
    bool audio_enabled = false;
    // With defer_audio the frame loop leaves synthesis to the caller, which
    // must call flush_audio() after each frame (a worker thread may do it
    // while the machine is idle).  Output is the same either way.
    bool defer_audio = false;

    // On a NES the main code of a busy frame does not finish before the next vertical
    // blank, and the game holds still for a frame.  With no_slowdown time stops at that
    // point until the main code is done, so that every frame is a new one.  Frames that
    // finish by themselves are not changed.
    bool no_slowdown = false;
    // Frames whose main code did not finish in time, with or without no_slowdown.
    std::uint32_t slow_frames = 0;

    u8 controller_state = 0;
    bool controller_strobe = false;
    u8 controller_shift = 0;

    // Frame timing and interrupt state.
    static constexpr std::uint32_t kFrameCycles = 29781u;
    std::uint32_t frame = 0;
    std::uint32_t frame_cycles = 0;
    std::uint32_t frame_limit = 0xFFFFFFFFu;
    std::int32_t last_sl = -1;
    unsigned extra_cycles = 0;
    std::uint64_t instructions = 0;
    u8 context_code = 0;
    std::vector<u8> interrupt_stack;

    // Optional trace of register writes (PPU, APU, MMC3) per frame.
    struct WriteEvent {
        u16 addr;
        u8 value;
        u16 pc;
        u8 context;
    };
    bool record_writes = false;
    std::vector<WriteEvent> ppu_writes;
    std::vector<WriteEvent> apu_writes;
    std::vector<WriteEvent> mmc3_writes;

    // Optional hooks: headless input schedule, per-frame observer and video.
    std::function<u8(std::uint32_t)> input_for_frame;
    std::function<void(Machine&)> on_frame_end;
    std::function<void(Machine&, const VideoFrame&)> on_video_frame;

    void power_on();
    // The console's RESET button: the memory stays as it is.
    void press_reset();
    // Everything that the game goes on from, except the program and the graphics.  Call
    // these between two frames, when all sound is synthesized.  After false the machine is
    // not usable until the next power_on().
    std::vector<u8> save_state() const;
    bool load_state(const u8* data, std::size_t size);
    // PRG bank mapped at a CPU address of $8000 or above (0 below it).
    u8 resolve_bank(u16 addr) const {
        const bool swapped = (bank_select & 0x40u) != 0u;
        switch (addr >> 13u) {
        case 4:
            return swapped ? 14u : static_cast<u8>(bank_regs[6] & 0x0Fu);
        case 5:
            return static_cast<u8>(bank_regs[7] & 0x0Fu);
        case 6:
            return swapped ? static_cast<u8>(bank_regs[6] & 0x0Fu) : 14u;
        case 7:
            return 15u;
        default:
            return 0u;
        }
    }
    u8 peek(u16 addr) const;

    // Bus access.  RAM and PRG are inline: generated code mostly uses constant
    // addresses, so these reduce to one array access.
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

    // Generated code calls begin_instruction() before each 6502 instruction.
    // It returns true when the frame limit is reached or an interrupt was taken.
    bool begin_instruction(u16 address) {
        if (frame >= frame_limit || nmi_pending || irq_pending) {
            if (stop_or_interrupt()) {
                return true;
            }
        }
        insn_pc = address;
        ++instructions;
        return false;
    }

    void finish_instruction(unsigned cycles) {
        const unsigned total = cycles + extra_cycles;
        extra_cycles = 0;
        advance(total);
    }

    void brk(u16 return_pc);
    void leave_interrupt();

    bool advance(unsigned cycles) {
        audio_pending_ += cycles;
        frame_cycles += cycles;
        return frame_cycles >= next_line_cycle_ && advance_lines();
    }

    // For run_block(): the main code is back in the loop that waits for the next frame.
    void main_code_waits() {
        if (catching_up_ && interrupt_stack.empty()) {
            finish_catching_up();
        }
    }

    // Synthesize all audio up to the current cycle.
    void flush_audio();

    // The music track that the game asked for last, and how often it asked.
    u8 music_track = 0;
    std::uint32_t music_starts = 0;

private:
    friend struct GameCodeAccess; // checks the layout
    template <class Io>
    void visit_state(Io& io);

    struct AudioWrite {
        std::uint32_t cycles; // CPU cycles since the previous write
        u16 addr;
        u8 value;
        bool effect;          // for a sound effect, not for the music
    };

    std::uint32_t next_line_cycle_ = 0;
    std::uint32_t audio_pending_ = 0;
    std::vector<AudioWrite> audio_writes_;

    // Time stands still from catch_up_start_ on.
    bool catching_up_ = false;
    std::uint32_t catch_up_start_ = 0;

    void begin_vblank_interrupt();
    void finish_catching_up();
    bool stop_or_interrupt();
    bool advance_lines();
    u8 read_io(u16 addr);
    void write_io(u16 addr, u8 value);
    u16 peek16(u16 addr) const;
    u8 read_prg(u16 addr) const {
        return prg[(static_cast<std::size_t>(resolve_bank(addr)) << 13u)
                   + (addr & 0x1FFFu)];
    }
    void write_mmc3(u16 addr, u8 value);
    u8 ppu_read(unsigned reg);
    void ppu_write(unsigned reg, u8 value);
    u8 io_read(u16 addr);
    void io_write(u16 addr, u8 value);
    void clock_irq_counter();
    void take_interrupt(u16 vector, bool is_brk, u16 return_pc);
    void record_video_event(u8 kind, u16 addr, u8 value);
};

} // namespace recca

#endif // RECCA_RUNTIME_MACHINE_HPP
