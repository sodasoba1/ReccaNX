#include "platform/game_state.hpp"

#include "platform/boot.hpp"
#include "runtime/game_info.hpp"

#include <algorithm>
#include <array>
#include <cstdarg>
#include <cstdio>
#include <utility>

namespace recca::platform {
namespace {

const Machine* current_machine = nullptr;

// Text in a buffer of fixed size.
struct Writer {
    char* text;
    std::size_t size;
    std::size_t used = 0;

    void add(const char* format, ...)
#if defined(__GNUC__)
        __attribute__((format(printf, 2, 3)))
#endif
    {
        std::va_list arguments;
        va_start(arguments, format);
        const int count = std::vsnprintf(text + used, size - used, format, arguments);
        va_end(arguments);
        used = std::min(used + static_cast<std::size_t>(std::max(count, 0)), size - 1u);
    }

    void add_place(const char* what, unsigned bank, unsigned address) {
        const GameLabel* const label = original_game() ? find_label(bank, address) : nullptr;
        if (label == nullptr) {
            add(" %s=%u:$%04X", what, bank, address);
        } else {
            add(" %s=%u:$%04X(%s+%u)", what, bank, address, label->name, address - label->address);
        }
    }
};

} // namespace

void describe_game(const Machine& machine, char* text, std::size_t size) {
    if (size == 0u) {
        return;
    }
    text[0] = '\0';
    Writer out{text, size};
    const auto& ram = machine.ram;
    out.add("frame=%u", machine.frame);
    out.add_place("code", machine.resolve_bank(machine.insn_pc), machine.insn_pc);
    const unsigned script = ram[game::kScriptPtr] + ram[game::kScriptPtr + 1u] * 0x100u;
    if (script >= 0x8000u) { // banks 8 and 9, and what they call in the fixed ones
        out.add_place("script", script >= 0xC000u ? 14u + ((script >> 13u) & 1u)
                                                  : 8u + ((script >> 13u) & 1u), script);
    }
    out.add(" first_stage=%u weapon=%u.%u option=%u lives=%u", ram[game::kStartStage] + 1u,
            ram[game::kMainWeapon], ram[game::kMainWeaponLevel], ram[game::kOptionType],
            ram[game::kLives]);
    constexpr std::size_t kSlots = 32u;
    std::array<std::uint8_t, 0x80> counts{};
    unsigned bullets = 0;
    for (std::size_t slot = 0; slot < kSlots; ++slot) {
        if ((ram[game::kEnemyFlags + slot] & 0x80u) != 0u) {
            ++counts[ram[game::kEnemyType + slot] & 0x7Fu];
        }
        bullets += (ram[game::kBulletFlags + slot] & 0x80u) != 0u ? 1u : 0u;
    }
    out.add(" bullets=%u enemies:", bullets);
    for (std::size_t type = 0; type < counts.size(); ++type) {
        if (counts[type] > 0u) {
            out.add(" %s x%u,", enemy_name(static_cast<unsigned>(type)), counts[type]);
        }
    }
}

void set_reported_machine(const Machine* machine) {
    current_machine = machine;
    if (machine != nullptr) {
        (void)original_game(); // reads its texts now and not after a crash
    }
}

const Machine* reported_machine() {
    return current_machine;
}

void RumbleWatch::note(std::uint8_t request) {
    if (request == 0xFFu) {
        return;
    }
    const std::uint8_t effect = request & 0x3Fu; // without the priority
    const Hit hit = effect == game::kSfxShipLost ? Hit::kShipLost
        : effect == game::kSfxBomb || effect == game::kSfxExplosionBig ? Hit::kBig
        : effect == game::kSfxExplosionSmall || effect == game::kSfxWreckSmall ? Hit::kSmall
                                                                            : Hit::kNone;
    hit_ = std::max(hit_, hit);
}

RumbleWatch::Hit RumbleWatch::take() {
    static_assert(kRequest == game::kSndRequestSfx);
    return std::exchange(hit_, Hit::kNone);
}

} // namespace recca::platform
