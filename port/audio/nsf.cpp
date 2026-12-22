#include "audio/nsf.hpp"

#include <algorithm>
#include <cstring>

namespace recca {
namespace {

constexpr double kCpuClockHz = 1789773.0;
constexpr std::size_t kBankSize = 0x1000u;
constexpr double kNtscPlaySeconds = 1.0 / 60.0988;
constexpr std::uint16_t kReturnAddress = 0x5000u; // nothing is there, so it marks the end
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
    const std::uint16_t speed = word(data + 0x6E); // microseconds
    header.play_seconds = speed == 0u ? kNtscPlaySeconds : speed / 1000000.0;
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
    const std::size_t data_size = file.size() - NsfHeader::kSize;
    const std::size_t minimum = header.banked ? kBankSize : 0x10000u - first;
    const std::size_t banks =
        (std::max(padding + data_size, minimum) + kBankSize - 1u) / kBankSize;
    self.rom_.assign(banks * kBankSize, 0u);
    std::copy(file.begin() + NsfHeader::kSize, file.end(),
              self.rom_.begin() + static_cast<std::ptrdiff_t>(padding));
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
    self.apu_.set_prg_reader([&self](std::uint16_t addr) { return self.read(addr); });
    self.apu_.power_on();
    for (std::uint16_t addr = 0x4000u; addr <= 0x4013u; ++addr) {
        self.apu_.write(addr, 0u);
    }
    self.apu_.write(0x4015u, 0x0Fu);
    self.apu_.write(0x4017u, 0x40u);
    self.cpu_.a = static_cast<std::uint8_t>(std::clamp(song, 1, header.songs) - 1);
    self.cpu_.x = 0; // NTSC
    self.run_routine(header.init, kInitCycles);
    self.silent_cycles_ = 0;
    self.cycles_due_ = 0.0;
    (void)self.apu_.take_samples();
    return player;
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

// Call a routine of the file and wait for its return.
void NsfPlayer::run_routine(std::uint16_t addr, unsigned max_cycles) {
    cpu_.s = 0xFFu;
    cpu_.call(addr, kReturnAddress);
    unsigned used = 0;
    while (cpu_.pc != kReturnAddress && used < max_cycles) {
        const unsigned cycles = cpu_.step();
        if (cycles == 0u) {
            break;
        }
        used += cycles;
        silent_cycles_ += cycles;
    }
    cycles_due_ -= used;
}

void NsfPlayer::play_once() {
    cycles_due_ += header_.play_seconds * kCpuClockHz;
    run_routine(header_.play, static_cast<unsigned>(kCpuClockHz * header_.play_seconds));
    if (cycles_due_ > 0.0) {
        const unsigned rest = static_cast<unsigned>(cycles_due_);
        silent_cycles_ += rest;
        cycles_due_ -= rest;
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
