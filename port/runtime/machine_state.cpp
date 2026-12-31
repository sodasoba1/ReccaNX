// What a Machine needs to go on from the same moment, without the program and the graphics,
// as bytes.  For saved states, for rewinding and for replays.
#include "runtime/machine.hpp"

#include <algorithm>
#include <cstring>
#include <type_traits>

namespace recca {
namespace {

class Saver {
public:
    explicit Saver(std::vector<u8>& out) : out_(out) {}
    template <class T>
    void operator()(T& value) {
        static_assert(std::is_arithmetic_v<T> || std::is_enum_v<T>);
        std::uint64_t bits = 0;
        std::memcpy(&bits, &value, sizeof(T)); // both computers store the low byte first
        for (std::size_t byte = 0; byte < sizeof(T); ++byte) {
            out_.push_back(static_cast<u8>(bits >> (8u * byte)));
        }
    }
    void bytes(u8* data, std::size_t size) { out_.insert(out_.end(), data, data + size); }
    std::size_t count(std::size_t size, std::size_t) {
        auto saved = static_cast<std::uint32_t>(size);
        (*this)(saved);
        return size;
    }
    bool good() const { return true; }

private:
    std::vector<u8>& out_;
};

class Loader {
public:
    Loader(const u8* data, std::size_t size) : at_(data), end_(data + size) {}
    template <class T>
    void operator()(T& value) {
        if (static_cast<std::size_t>(end_ - at_) < sizeof(T)) {
            good_ = false;
            return;
        }
        if constexpr (std::is_same_v<T, bool>) {
            value = *at_ != 0u;
        } else {
            std::memcpy(&value, at_, sizeof(T));
        }
        at_ += sizeof(T);
    }
    void bytes(u8* data, std::size_t size) {
        if (static_cast<std::size_t>(end_ - at_) < size) {
            good_ = false;
            return;
        }
        std::copy_n(at_, size, data);
        at_ += size;
    }
    std::size_t count(std::size_t, std::size_t most) {
        std::uint32_t saved = 0;
        (*this)(saved);
        good_ = good_ && saved <= most;
        return good_ ? saved : 0u;
    }
    bool good() const { return good_; }
    bool done() const { return good_ && at_ == end_; }

private:
    const u8* at_;
    const u8* end_;
    bool good_ = true;
};

template <class Io>
void visit_video(Io& io, VideoState& video) {
    io(video.ppuctrl);
    io(video.ppumask);
    io(video.t);
    io(video.v);
    io(video.fine_x);
    io(video.write_toggle);
    io(video.oam_addr);
    io(video.mirroring);
    io(video.bank_select);
    io.bytes(video.bank_regs.data(), video.bank_regs.size());
    io.bytes(video.vram.data(), video.vram.size());
    io.bytes(video.palette.data(), video.palette.size());
    io.bytes(video.oam.data(), video.oam.size());
}

} // namespace

template <class Io>
void Machine::visit_state(Io& io) {
    io(a);
    io(x);
    io(y);
    io(sp);
    io(p);
    io(pc);
    io(insn_pc);
    io.bytes(ram.data(), ram.size());
    io.bytes(prg_ram.data(), prg_ram.size());
    io(bank_select);
    io.bytes(bank_regs.data(), bank_regs.size());
    io(mirroring);
    io(prg_ram_protect);
    io(irq_latch);
    io(irq_counter);
    io(irq_reload);
    io(irq_enable);
    io(irq_pending);
    io(ppuctrl);
    io(ppumask);
    io(vblank);
    io(sprite0);
    io(nmi_pending);
    io(in_nmi);
    io(sprite0_line);
    io.bytes(oam.data(), oam.size());
    io(oam_addr);
    visit_video(io, video);
    io(video_frame.frame);
    visit_video(io, video_frame.start);
    constexpr std::size_t kMostEvents = 20000u;
    video_frame.events.resize(io.count(video_frame.events.size(), kMostEvents));
    for (VideoEvent& event : video_frame.events) {
        io(event.kind);
        io(event.addr);
        io(event.value);
        io(event.scanline);
    }
    io(no_slowdown);
    io(slow_frames);
    io(controller_state);
    io(controller_strobe);
    io(controller_shift);
    io(frame);
    io(frame_cycles);
    io(last_sl);
    io(extra_cycles);
    io(instructions);
    io(context_code);
    constexpr std::size_t kMostNested = 16u;
    interrupt_stack.resize(io.count(interrupt_stack.size(), kMostNested));
    io.bytes(interrupt_stack.data(), interrupt_stack.size());
    io(music_track);
    io(music_starts);
    io(next_line_cycle_);
    io(catching_up_);
    io(catch_up_start_);
    apu.visit_state(io);
}

std::vector<u8> Machine::save_state() const {
    std::vector<u8> result;
    result.reserve(16000u);
    Saver saver(result);
    // Saving only reads, but the list of members is shared with loading.
    const_cast<Machine*>(this)->visit_state(saver);
    return result;
}

bool Machine::load_state(const u8* data, std::size_t size) {
    Loader loader(data, size);
    visit_state(loader);
    audio_pending_ = 0;
    audio_writes_.clear();
    ppu_writes.clear();
    apu_writes.clear();
    mmc3_writes.clear();
    return loader.done();
}

} // namespace recca
