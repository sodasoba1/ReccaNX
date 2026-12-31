#include "audio/nsf.hpp"

#include <algorithm>
#include <cstring>

namespace recca {
namespace {

constexpr double kCpuClockHz = 1789773.0;
constexpr std::size_t kBankSize = 0x1000u;
constexpr double kPalClockHz = 1662607.0;
constexpr double kNtscPlaySeconds = 1.0 / 60.0988;
constexpr double kPalPlaySeconds = 1.0 / 50.0070;
// Nothing is at these addresses, so they mark the end of a routine.
constexpr std::uint16_t kReturnAddress = 0x5000u;
constexpr std::uint16_t kInterruptEnd = 0x5001u;
constexpr unsigned kDmaCycles = 4u; // the CPU waits while the chip fetches a byte of a sample
constexpr unsigned kInitCycles = 4u * 1789773u;   // some songs unpack data first

std::uint16_t word(const std::uint8_t* data) {
    return static_cast<std::uint16_t>(data[0] | (data[1] << 8u));
}

} // namespace

bool NsfHeader::parse(const std::uint8_t* data, std::size_t size, NsfHeader& header) {
    if (size <= kSize || std::memcmp(data, "NESM\x1A", 5) != 0 || data[0x06] == 0u) {
        return false;
    }
    header.songs = data[0x06];
    header.first_song = std::clamp<int>(data[0x07], 1, header.songs);
    header.load = word(data + 0x08);
    header.init = word(data + 0x0A);
    header.play = word(data + 0x0C);
    header.pal = (data[0x7A] & 3u) == 1u; // 2 is for both
    const std::uint16_t speed = word(data + (header.pal ? 0x78 : 0x6E)); // microseconds
    header.play_seconds = speed != 0u ? speed / 1000000.0
        : header.pal ? kPalPlaySeconds : kNtscPlaySeconds;
    std::copy_n(data + 0x70, header.banks.size(), header.banks.begin());
    header.banked = std::any_of(header.banks.begin(), header.banks.end(),
                                [](std::uint8_t bank) { return bank != 0u; });
    header.extra_chips = data[0x7B];
    return header.load >= 0x8000u || header.banked
        || ((header.extra_chips & kChipDiskSystem) != 0u && header.load >= 0x6000u);
}

std::unique_ptr<NsfPlayer> NsfPlayer::create(const std::vector<std::uint8_t>& file, int song) {
    NsfHeader header;
    if (!NsfHeader::parse(file.data(), file.size(), header)) {
        return nullptr;
    }
    std::unique_ptr<NsfPlayer> player(new NsfPlayer());
    player->header_ = header;

    // The data starts at the load address; the space before it in its bank is empty.
    NsfPlayer& self = *player;
    const bool disk = self.uses(kChipDiskSystem);
    const std::size_t first = disk ? 0x6000u : 0x8000u;
    const std::size_t padding = header.banked ? header.load % kBankSize : header.load - first;
    // The second version of the format can have more than the program after it.
    const std::size_t stated = file[0x7D] | (file[0x7E] << 8u) | (file[0x7F] << 16u);
    const std::size_t there = file.size() - NsfHeader::kSize;
    const std::size_t data_size = file[0x05] >= 2u && stated > 0u ? std::min(stated, there) : there;
    const std::size_t minimum = header.banked ? kBankSize : 0x10000u - first;
    const std::size_t banks =
        (std::max(padding + data_size, minimum) + kBankSize - 1u) / kBankSize;
    self.rom_.assign(banks * kBankSize, 0u);
    std::copy_n(file.begin() + NsfHeader::kSize, data_size,
              self.rom_.begin() + static_cast<std::ptrdiff_t>(padding));
    const std::vector<std::uint8_t> program = self.rom_;
    self.start(song);
    self.run_init(kInitCycles);
    if (self.cpu_.pc != kReturnAddress) {
        // It never returns, but plays on by itself.  From the start again, to hear it all
        self.rom_ = program;
        self.start(song);
        self.endless_init_ = true;
    }
    self.silent_cycles_ = 0;
    self.cycles_due_ = 0.0;
    (void)self.apu_.take_samples();
    return player;
}

// Everything as it is when init is called.
void NsfPlayer::start(int song) {
    NsfPlayer& self = *this;
    const NsfHeader& header = header_;
    const bool disk = uses(kChipDiskSystem);
    ram_.fill(0u);
    work_ram_.fill(0u);
    silent_cycles_ = 0;
    for (std::size_t slot = 0; slot < self.bank_.size(); ++slot) {
        // The Disk System's first two banks are the last two of the header.
        self.select_bank(slot, header.banked ? header.banks[(slot + 6u) % 8u]
                         : static_cast<std::uint8_t>(slot - (disk ? 0u : slot < 2u ? slot : 2u)));
    }

    std::vector<SoundChip*> extra;
    self.chips_ = make_sound_chips(header.extra_chips);
    for (const std::unique_ptr<SoundChip>& chip : self.chips_) {
        extra.push_back(chip.get());
    }
    self.apu_.set_extra_chips(std::move(extra));
    self.apu_.set_prg_reader([&self](std::uint16_t addr) {
        self.stolen_cycles_ += kDmaCycles;
        return self.read(addr);
    });
    self.apu_.set_pal(header.pal);
    self.apu_.power_on();
    for (std::uint16_t addr = 0x4000u; addr <= 0x4013u; ++addr) {
        self.apu_.write(addr, 0u);
    }
    self.apu_.write(0x4015u, 0x0Fu);
    self.apu_.write(0x4017u, 0x40u);
    self.cpu_.a = static_cast<std::uint8_t>(std::clamp(song, 1, header.songs) - 1);
    self.cpu_.x = header.pal ? 1u : 0u;
    self.cpu_.y = 0;
    self.cpu_.s = 0xFFu;
    self.cpu_.call(header.init, kReturnAddress);
}

void NsfPlayer::select_bank(std::size_t slot, std::uint8_t bank) {
    bank_[slot] = (bank * kBankSize) % rom_.size();
}

// Let the sound chips run up to now, before a change.
void NsfPlayer::catch_up() {
    apu_.clock_cpu(silent_cycles_);
    silent_cycles_ = 0;
}

std::uint8_t NsfPlayer::read(std::uint16_t addr) {
    if (addr < 0x2000u) {
        return ram_[addr & 0x07FFu];
    }
    if (addr >= 0x8000u || (addr >= 0x6000u && uses(kChipDiskSystem))) {
        return rom_[bank_[(addr - 0x6000u) / kBankSize] + addr % kBankSize];
    }
    if (addr >= 0x6000u) {
        return work_ram_[addr - 0x6000u];
    }
    if (addr == 0x2002u) { // some wait for the picture, although nothing draws one
        const bool blank = blank_;
        blank_ = false;
        return blank ? 0x80u : 0u;
    }
    if (addr == 0x4015u) {
        catch_up();
        return apu_.read_status();
    }
    if (uses(kChipMmc5)) {
        const unsigned product = factors_[0] * factors_[1];
        if (addr == 0x5205u || addr == 0x5206u) {
            return static_cast<std::uint8_t>(addr == 0x5205u ? product : product >> 8u);
        }
        if (addr >= 0x5C00u) {
            return chip_ram_[addr - 0x5C00u];
        }
    }
    std::uint8_t value = 0;
    if (addr >= 0x4020u && !chips_.empty()) {
        catch_up();
        for (const std::unique_ptr<SoundChip>& chip : chips_) {
            if (chip->read(addr, value)) {
                break;
            }
        }
    }
    return value;
}

void NsfPlayer::write(std::uint16_t addr, std::uint8_t value) {
    if (addr < 0x2000u) {
        ram_[addr & 0x07FFu] = value;
        return;
    }
    if (addr >= 0x4000u && addr <= 0x4017u) {
        catch_up();
        apu_.write(addr, value);
        return;
    }
    if (addr >= 0x4020u && !chips_.empty()) {
        catch_up();
        for (const std::unique_ptr<SoundChip>& chip : chips_) {
            chip->write(addr, value);
        }
    }
    const bool disk = uses(kChipDiskSystem);
    if (addr >= (disk ? 0x5FF6u : 0x5FF8u) && addr <= 0x5FFFu && header_.banked) {
        select_bank(addr - 0x5FF6u, value);
    } else if (uses(kChipMmc5) && (addr == 0x5205u || addr == 0x5206u)) {
        factors_[addr - 0x5205u] = value;
    } else if (uses(kChipMmc5) && addr >= 0x5C00u && addr < 0x6000u) {
        chip_ram_[addr - 0x5C00u] = value;
    } else if (disk && addr >= 0x6000u && addr < 0xE000u) {
        rom_[bank_[(addr - 0x6000u) / kBankSize] + addr % kBankSize] = value;
    } else if (addr >= 0x6000u && addr < 0x8000u) {
        work_ram_[addr - 0x6000u] = value;
    }
}

// One instruction, or nothing if the CPU has stopped.
unsigned NsfPlayer::step_cpu() {
    const unsigned cycles = cpu_.step();
    if (cycles == 0u) {
        return 0;
    }
    const unsigned used = cycles + stolen_cycles_;
    stolen_cycles_ = 0;
    silent_cycles_ += used;
    return used;
}

void NsfPlayer::run_init(unsigned max_cycles) {
    unsigned used = 0;
    while (cpu_.pc != kReturnAddress && used < max_cycles) {
        const unsigned cycles = step_cpu();
        if (cycles == 0u) {
            cpu_.pc = kReturnAddress;
        }
        used += cycles;
    }
}

// The time from one call of play to the next.  A tune that plays samples by itself can take
// longer than that; then the next call has to wait.
void NsfPlayer::play_once() {
    cycles_due_ += header_.play_seconds * (header_.pal ? kPalClockHz : kCpuClockHz);
    blank_ = true;
    if (cpu_.pc == kReturnAddress) {
        cpu_.s = 0xFFu;
        cpu_.call(header_.play, kReturnAddress);
    } else if (endless_init_ && !in_interrupt_) {
        interrupted_ = cpu_.registers();
        in_interrupt_ = true;
        cpu_.call(header_.play, kInterruptEnd);
    }
    while (cycles_due_ >= 1.0) {
        if (in_interrupt_ && cpu_.pc == kInterruptEnd) {
            cpu_.set_registers(interrupted_);
            in_interrupt_ = false;
        }
        const unsigned cycles = cpu_.pc == kReturnAddress ? 0u : step_cpu();
        if (cycles == 0u) { // nothing to do until the next call
            const auto rest = static_cast<unsigned>(cycles_due_);
            silent_cycles_ += rest;
            cycles_due_ -= rest;
            cpu_.pc = in_interrupt_ ? kInterruptEnd : kReturnAddress;
            break;
        }
        cycles_due_ -= cycles;
    }
    catch_up();
    ready_ = apu_.take_stereo();
    ready_used_ = 0;
}

void NsfPlayer::set_channel_options(const ChannelOptions& options) {
    apu_.set_channel_options(options);
}

bool NsfPlayer::render(float* samples, std::size_t frames) {
    for (std::size_t frame = 0; frame < frames; ++frame) {
        while (ready_used_ == ready_.size()) {
            play_once();
        }
        samples[2u * frame] = ready_[ready_used_++];
        samples[2u * frame + 1u] = ready_[ready_used_++];
    }
    return true;
}

} // namespace recca
