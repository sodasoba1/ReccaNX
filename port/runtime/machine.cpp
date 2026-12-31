#include "runtime/machine.hpp"

#include "runtime/game_info.hpp"

#include <algorithm>

namespace recca {

namespace {

// First CPU cycle of each scanline: 341 PPU dots, 3 dots per CPU cycle.  One
// instruction can run past the end of the frame, hence the extra lines.
using LineStarts = std::array<std::uint32_t, 280>;

const LineStarts& line_starts() {
    static const LineStarts starts = [] {
        LineStarts table{};
        for (std::uint32_t line = 0; line < table.size(); ++line) {
            table[line] = (line * 341u + 2u) / 3u;
        }
        return table;
    }();
    return starts;
}

// The APU channel that a register belongs to: pulse 1, pulse 2, triangle, noise, DMC.
unsigned audio_channel(u16 addr) {
    return addr < 0x4010u ? (addr - 0x4000u) / 4u : 4u;
}

} // namespace

void Machine::power_on() {
    a = 0;
    x = 0;
    y = 0;
    sp = 0xFDu;
    p = 0x24u;
    insn_pc = 0;
    ram.fill(0);
    prg_ram.fill(0);
    oam.fill(0);
    oam_addr = 0;
    video.power_on();
    apu.power_on();
    apu.set_prg_reader([this](u16 address) { return peek(address); });

    bank_select = 0;
    bank_regs = {0, 2, 4, 5, 6, 7, 0, 1};
    mirroring = 0;
    prg_ram_protect = 0;
    irq_latch = 0;
    irq_counter = 0;
    irq_reload = false;
    irq_enable = false;
    irq_pending = false;

    ppuctrl = 0;
    ppumask = 0;
    vblank = false;
    sprite0 = false;
    nmi_pending = false;
    in_nmi = false;
    controller_state = 0;
    controller_strobe = false;
    music_track = 0;
    music_starts = 0;
    controller_shift = 0;

    frame = 0;
    frame_cycles = 0;
    last_sl = -1;
    next_line_cycle_ = 0;
    slow_frames = 0;
    catching_up_ = false;
    audio_pending_ = 0;
    audio_writes_.clear();
    extra_cycles = 0;
    instructions = 0;
    context_code = 0;
    interrupt_stack.clear();
    video_frame.frame = 0;
    video_frame.start = video;
    video_frame.events.clear();
    ppu_writes.clear();
    apu_writes.clear();
    mmc3_writes.clear();
    pc = peek16(0xFFFCu);
}

void Machine::press_reset() {
    const auto memory = ram;
    const auto cartridge_memory = prg_ram;
    power_on();
    ram = memory;
    prg_ram = cartridge_memory;
}

u16 Machine::peek16(u16 addr) const {
    return static_cast<u16>(static_cast<u16>(peek(addr))
        | (static_cast<u16>(peek(static_cast<u16>(addr + 1u))) << 8u));
}

u8 Machine::peek(u16 addr) const {
    const unsigned address = static_cast<unsigned>(addr);
    if (address >= 0x8000u) {
        return read_prg(addr);
    }
    if (address < 0x2000u) {
        return ram[address & 0x07FFu];
    }
    if (address >= 0x6000u && address < 0x8000u) {
        return prg_ram[static_cast<std::size_t>(address - 0x6000u)];
    }
    return 0;
}

u8 Machine::read_io(u16 addr) {
    if (addr < 0x4000u) {
        return ppu_read(addr & 0x0007u);
    }
    if (addr < 0x4020u) {
        return io_read(addr);
    }
    if (addr >= 0x6000u) {
        return prg_ram[addr - 0x6000u];
    }
    return 0;
}

void Machine::write_io(u16 addr, u8 value) {
    const unsigned address = static_cast<unsigned>(addr);
    if (record_writes) {
        if (address >= 0x2000u && address < 0x4000u) {
            ppu_writes.push_back(WriteEvent{
                static_cast<u16>(0x2000u + (address & 0x0007u)), value, insn_pc, context_code});
        } else if (address >= 0x4000u && address < 0x4020u) {
            apu_writes.push_back(WriteEvent{addr, value, insn_pc, context_code});
        } else if (address >= 0x8000u) {
            mmc3_writes.push_back(WriteEvent{addr, value, insn_pc, context_code});
        }
    }
    if (address < 0x4000u) {
        ppu_write(address & 0x0007u, value);
        return;
    }
    if (address < 0x4020u) {
        io_write(addr, value);
        return;
    }
    if (address >= 0x6000u && address < 0x8000u) {
        prg_ram[static_cast<std::size_t>(address - 0x6000u)] = value;
        return;
    }
    if (address >= 0x8000u) {
        write_mmc3(addr, value);
    }
}

void Machine::record_video_event(u8 kind, u16 addr, u8 value) {
    if (!record_video) {
        return;
    }
    video_frame.events.push_back(VideoEvent{
        kind, addr, value, static_cast<std::int16_t>(last_sl)});
}

void Machine::write_mmc3(u16 addr, u8 value) {
    const unsigned video_register = static_cast<unsigned>(addr) & 0xE001u;
    if (video_register == 0x8000u || video_register == 0x8001u || video_register == 0xA000u) {
        record_video_event(VideoEvent::kMapperWrite, addr, value);
    }
    video.write_mmc3(addr, value);
    switch (static_cast<unsigned>(addr) & 0xE001u) {
    case 0x8000u:
        if (((bank_select ^ value) & 0x40u) != 0u) {
            flush_audio(); // DMC fetches read $C000-$DFFF, which this remaps
        }
        bank_select = value;
        break;
    case 0x8001u:
        bank_regs[bank_select & 0x07u] = value;
        break;
    case 0xA000u:
        mirroring = static_cast<u8>(value & 0x01u);
        break;
    case 0xA001u:
        prg_ram_protect = value;
        break;
    case 0xC000u:
        irq_latch = value;
        break;
    case 0xC001u:
        irq_counter = 0;
        irq_reload = true;
        break;
    case 0xE000u:
        irq_enable = false;
        irq_pending = false;
        break;
    case 0xE001u:
        irq_enable = true;
        break;
    default:
        break;
    }
}

void Machine::clock_irq_counter() {
    if (irq_counter == 0 || irq_reload) {
        irq_counter = irq_latch;
        irq_reload = false;
    } else {
        irq_counter = static_cast<u8>(irq_counter - 1u);
    }
    if (irq_counter == 0 && irq_enable) {
        irq_pending = true;
    }
}

u8 Machine::ppu_read(unsigned reg) {
    if (reg == 2u) {
        const u8 value = static_cast<u8>((vblank ? 0x80u : 0u) | (sprite0 ? 0x40u : 0u));
        vblank = false;
        video.reset_latch();
        return value;
    }
    return 0;
}

void Machine::ppu_write(unsigned reg, u8 value) {
    record_video_event(VideoEvent::kPpuWrite, static_cast<u16>(0x2000u + reg), value);
    video.write_ppu(reg, value);
    switch (reg) {
    case 0u: {
        const bool was_enabled = (ppuctrl & 0x80u) != 0u;
        ppuctrl = value;
        if (!was_enabled && (value & 0x80u) != 0u && vblank && !catching_up_) {
            nmi_pending = true;
        }
        break;
    }
    case 1u:
        ppumask = value;
        break;
    case 3u:
        oam_addr = value;
        break;
    case 4u: {
        oam[oam_addr] = value;
        oam_addr = static_cast<u8>(oam_addr + 1u);
        break;
    }
    default:
        break;
    }
}

u8 Machine::io_read(u16 addr) {
    if (addr == 0x4015u) {
        if (!audio_enabled) {
            return 0u;
        }
        flush_audio();
        return apu.read_status();
    }
    if (addr == 0x4016u) {
        const u8 bit = static_cast<u8>(controller_shift & 0x01u);
        controller_shift = static_cast<u8>((controller_shift >> 1u) | 0x80u);
        return static_cast<u8>(0x40u | bit);
    }
    return 0;
}

void Machine::io_write(u16 addr, u8 value) {
    // The sound driver ($CB25) takes the request in $00 ($FF = none) and clears $4011
    // while it sets the track up ($CFBB).
    if (addr == 0x4011u && ram[0] != 0xFFu) {
        music_track = ram[0];
        ++music_starts;
    }
    if (audio_enabled && addr >= 0x4000u && addr <= 0x4017u
        && addr != 0x4014u && addr != 0x4016u) {
        // The sound driver notes which of its tracks plays on each channel ($CD5F):
        // 0-4 are the music, 5-9 the sound effects.
        const unsigned track = ram[0x0300u + audio_channel(addr)] & 0x1Fu;
        audio_writes_.push_back(AudioWrite{audio_pending_, addr, value, track >= 5u});
        audio_pending_ = 0;
    }
    if (addr == 0x4016u) {
        const bool strobe = (value & 0x01u) != 0u;
        if (controller_strobe && !strobe) {
            controller_shift = controller_state;
        }
        controller_strobe = strobe;
        if (strobe) {
            controller_shift = controller_state;
        }
        return;
    }
    if (addr == 0x4014u) {
        extra_cycles = 513u;
        const u16 base = static_cast<u16>(static_cast<unsigned>(value) << 8u);
        for (unsigned i = 0; i < 0x100u; ++i) {
            oam[i] = peek(static_cast<u16>(base + i));
        }
        video.oam = oam;
        if (record_video) {
            for (unsigned i = 0; i < 0x100u; ++i) {
                record_video_event(VideoEvent::kOamByte, static_cast<u16>(i), oam[i]);
            }
        }
    }
}

void Machine::flush_audio() {
    for (const AudioWrite& event : audio_writes_) {
        apu.clock_cpu(event.cycles);
        apu.set_channel_effect(audio_channel(event.addr), event.effect);
        apu.write(event.addr, event.value);
    }
    audio_writes_.clear();
    if (audio_enabled) {
        apu.clock_cpu(audio_pending_);
    }
    audio_pending_ = 0;
}

// The main code has at most this long to catch up, in frames, because it may also wait
// for something that only comes with time.
constexpr std::uint32_t kLongestCatchUp = 2u;

void Machine::begin_vblank_interrupt() {
    const bool waiting = insn_pc >= game_info().wait_frame && insn_pc <= game_info().wait_frame_end;
    if (waiting || !interrupt_stack.empty()) {
        nmi_pending = true;
        return;
    }
    ++slow_frames;
    if (!no_slowdown) {
        nmi_pending = true;
        return;
    }
    catching_up_ = true;
    catch_up_start_ = frame_cycles;
}

void Machine::finish_catching_up() {
    const std::uint32_t extra = frame_cycles - catch_up_start_;
    frame_cycles = catch_up_start_;
    audio_pending_ -= std::min(audio_pending_, extra);
    catching_up_ = false;
    next_line_cycle_ = 0;
    nmi_pending = true;
}

bool Machine::advance_lines() {
    if (catching_up_) {
        finish_catching_up();
        return true;
    }
    const bool rendering = (ppumask & 0x18u) != 0u;
    const auto& starts = line_starts();
    while (frame_cycles >= starts[static_cast<std::size_t>(last_sl + 1)]) {
        ++last_sl;
        const std::int32_t s = last_sl;
        if (s < 240 && rendering) {
            clock_irq_counter();
            if (s >= sprite0_line) {
                sprite0 = true;
            }
        } else if (s == 241) {
            vblank = true;
            if ((ppuctrl & 0x80u) != 0u) {
                begin_vblank_interrupt();
            }
        } else if (s == 261) {
            vblank = false;
            sprite0 = false;
        }
    }
    if (catching_up_) {
        next_line_cycle_ = frame_cycles + kLongestCatchUp * kFrameCycles;
        return false;
    }
    if (frame_cycles < kFrameCycles) {
        next_line_cycle_ = std::min(starts[static_cast<std::size_t>(last_sl + 1)],
                                    kFrameCycles);
        return false;
    }

    frame_cycles -= kFrameCycles;
    last_sl = -1;
    next_line_cycle_ = 0;
    if (!defer_audio) {
        flush_audio();
    }
    if (record_video && on_video_frame) {
        on_video_frame(*this, video_frame);
    }
    ++frame;
    video_frame.frame = frame;
    if (record_video) {
        video_frame.start = video;
        video_frame.events.clear();
    }
    if (input_for_frame) {
        controller_state = input_for_frame(frame);
    }
    if (on_frame_end) {
        on_frame_end(*this);
    }
    return true;
}

// Slow path of begin_instruction(): something may stop the current block.
bool Machine::stop_or_interrupt() {
    if (frame >= frame_limit) {
        return true;
    }
    if (nmi_pending) {
        nmi_pending = false;
        in_nmi = true;
        take_interrupt(0xFFFAu, false, pc);
        finish_instruction(7u);
        return true;
    }
    if (irq_pending && (p & kFlagIrqDisable) == 0u) {
        take_interrupt(0xFFFEu, false, pc);
        finish_instruction(7u);
        return true;
    }
    return false;
}

void Machine::take_interrupt(u16 vector, bool is_brk, u16 return_pc) {
    push(static_cast<u8>((static_cast<unsigned>(return_pc) >> 8u) & 0xFFu));
    push(static_cast<u8>(static_cast<unsigned>(return_pc) & 0xFFu));
    u8 flags = static_cast<u8>(p | kFlagUnused);
    if (is_brk) {
        flags = static_cast<u8>(flags | kFlagBreak);
    } else {
        flags = static_cast<u8>(flags & static_cast<u8>(~kFlagBreak));
    }
    push(flags);
    p = static_cast<u8>(p | kFlagIrqDisable);
    const u8 context = vector == 0xFFFAu ? 1u : 2u;
    interrupt_stack.push_back(context);
    context_code = context;
    pc = peek16(vector);
}

void Machine::brk(u16 return_pc) {
    take_interrupt(0xFFFEu, true, return_pc);
}

void Machine::leave_interrupt() {
    in_nmi = false;
    if (!interrupt_stack.empty()) {
        interrupt_stack.pop_back();
    }
    context_code = interrupt_stack.empty() ? 0u : interrupt_stack.back();
}

} // namespace recca
