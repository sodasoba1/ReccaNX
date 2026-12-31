#include "platform/game_run.hpp"

#include "platform/random_game.hpp"
#include "runtime/dispatch.hpp"
#include "runtime/game_info.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <memory>
#include <utility>

namespace recca::platform {
namespace {

constexpr std::uint8_t kInUse = 0x80u;
constexpr std::size_t kSlots = 32u; // of enemies and of their bullets
constexpr std::size_t kEnemyXFrac = 0x04B1u;
constexpr std::size_t kEnemyYFrac = 0x0531u;
constexpr std::size_t kBulletXFrac = 0x0751u;
constexpr std::size_t kBulletYFrac = 0x06D1u;
constexpr std::size_t kClock = 0x007Fu; // M M S S C C as tiles
constexpr std::uint8_t kDigitTile = 0x20u;
constexpr std::uint8_t kShipHalf = 3u;      // for bullets, in pixels
constexpr std::uint8_t kSmallShipHalf = 1u;
// The sizes of the ship are in front of those of the enemies: four widths, four heights.
constexpr std::size_t kShipWidthBefore = 8u;
constexpr std::size_t kShipHeightBefore = 4u;

// Things that fly by themselves.  Beams that belong to an enemy keep their place.
bool slow_bullet(unsigned type) {
    switch (type) {
    case 0x00: case 0x01: case 0x02: case 0x04: case 0x06: case 0x08: case 0x09: case 0x0D:
    case 0x0E: case 0x0F:
        return true;
    default:
        return false;
    }
}

bool slow_missile(unsigned type) {
    return type >= 0x41u && type <= 0x4Bu && type != 0x47u;
}

// Where everything was before a frame, to take back a part of the way that it moved.
class SlowShots {
public:
    SlowShots(Machine& machine, int quarters) : machine_(machine), quarters_(quarters) {
        for (std::size_t slot = 0; slot < kSlots; ++slot) {
            read(slot, before_[slot]);
        }
    }

    void finish() {
        for (std::size_t slot = 0; slot < kSlots; ++slot) {
            Pair now;
            read(slot, now);
            const Pair& old = before_[slot];
            if (now.bullet_type >= 0 && now.bullet_type == old.bullet_type) {
                move(game::kBulletX + slot, kBulletXFrac + slot, old.bullet_x);
                move(game::kBulletY + slot, kBulletYFrac + slot, old.bullet_y);
            }
            if (now.enemy_type >= 0 && now.enemy_type == old.enemy_type) {
                move(game::kEnemyX + slot, kEnemyXFrac + slot, old.enemy_x);
                move(game::kEnemyY + slot, kEnemyYFrac + slot, old.enemy_y);
            }
        }
    }

private:
    struct Pair {
        int bullet_type = -1; // -1 = none that is slowed down
        int bullet_x = 0;
        int bullet_y = 0;
        int enemy_type = -1;
        int enemy_x = 0;
        int enemy_y = 0;
    };

    Machine& machine_;
    int quarters_;
    std::array<Pair, kSlots> before_{};

    int position(std::size_t whole, std::size_t part) const {
        return machine_.ram[whole] * 256 + machine_.ram[part];
    }

    void read(std::size_t slot, Pair& pair) const {
        const auto& ram = machine_.ram;
        if ((ram[game::kBulletFlags + slot] & kInUse) != 0u && slow_bullet(ram[game::kBulletType + slot])) {
            pair.bullet_type = ram[game::kBulletType + slot];
            pair.bullet_x = position(game::kBulletX + slot, kBulletXFrac + slot);
            pair.bullet_y = position(game::kBulletY + slot, kBulletYFrac + slot);
        }
        if ((ram[game::kEnemyFlags + slot] & kInUse) != 0u && slow_missile(ram[game::kEnemyType + slot])) {
            pair.enemy_type = ram[game::kEnemyType + slot];
            pair.enemy_x = position(game::kEnemyX + slot, kEnemyXFrac + slot);
            pair.enemy_y = position(game::kEnemyY + slot, kEnemyYFrac + slot);
        }
    }

    void move(std::size_t whole, std::size_t part, int old) {
        constexpr int kFarthest = 20 * 256; // more is a new one in the same slot
        const int way = position(whole, part) - old;
        if (way == 0 || way > kFarthest || way < -kFarthest) {
            return;
        }
        const int now = old + way * quarters_ / 4;
        machine_.ram[whole] = static_cast<std::uint8_t>(now / 256);
        machine_.ram[part] = static_cast<std::uint8_t>(now % 256);
    }
};

class Writer {
public:
    void number(std::uint32_t value) {
        for (unsigned byte = 0; byte < 4u; ++byte) {
            data.push_back(static_cast<std::uint8_t>(value >> (8u * byte)));
        }
    }
    void bytes(const std::uint8_t* from, std::size_t size) {
        number(static_cast<std::uint32_t>(size));
        data.insert(data.end(), from, from + size);
    }
    void text(const std::string& value) {
        bytes(reinterpret_cast<const std::uint8_t*>(value.data()), value.size());
    }
    std::vector<std::uint8_t> data;
};

class Reader {
public:
    explicit Reader(const std::vector<std::uint8_t>& data) : data_(data) {}
    std::uint32_t number() {
        if (data_.size() - at_ < 4u) {
            good = false;
            return 0;
        }
        std::uint32_t value = 0;
        for (unsigned byte = 0; byte < 4u; ++byte) {
            value |= static_cast<std::uint32_t>(data_[at_++]) << (8u * byte);
        }
        return value;
    }
    std::vector<std::uint8_t> bytes() {
        const std::uint32_t size = number();
        if (!good || data_.size() - at_ < size) {
            good = false;
            return {};
        }
        const auto start = data_.begin() + static_cast<std::ptrdiff_t>(at_);
        at_ += size;
        return {start, start + static_cast<std::ptrdiff_t>(size)};
    }
    std::string text() {
        const std::vector<std::uint8_t> value = bytes();
        return {value.begin(), value.end()};
    }
    bool good = true;

private:
    const std::vector<std::uint8_t>& data_;
    std::size_t at_ = 0;
};

constexpr std::uint32_t kFileMark = 0x474E4352u; // "RCNG"
constexpr std::uint32_t kFileVersion = 1u;

template <class Number>
void visit_rules(RunRules& rules, const Number& number) {
    number(rules.boot.stage);
    number(rules.boot.boss);
    number(rules.boot.part);
    number(rules.boot.weapon);
    number(rules.boot.weapon_level);
    number(rules.boot.option);
    number(rules.boot.time_limit);
}

bool in_range(const RunRules& rules) {
    const BootOptions& boot = rules.boot;
    return boot.mode < StartMode::kCount && boot.stage >= 1 && boot.stage <= kStageCount
        && boot.boss >= 1 && boot.boss <= kBossCount && boot.part >= 0
        && boot.part <= part_count(boot.stage) && boot.weapon >= 0 && boot.weapon <= kWeaponCount
        && boot.weapon_level >= 1 && boot.weapon_level <= kWeaponLevels && boot.option >= 0
        && boot.option <= kOptionCount && boot.time_limit >= 0 && boot.time_limit < kTimeLimitSteps;
}

} // namespace

void GameRun::prepare(const PrgRom& base, const RunRules& rules) {
    rules_ = rules;
    machine_.prg = base;
    if (rules.boot.mode == StartMode::kRandom) {
        shuffle_game(machine_.prg, rules.boot.random);
    } else if (rules.boot.mode == StartMode::kBossRush) {
        write_boss_rush(machine_.prg);
    } else {
        place_unused_enemies(machine_, base, rules.enemy_00, rules.enemy_3e);
    }
    ship_size_ = base[game_info().hitboxes[0] - kShipWidthBefore];
    apply_flags(0);
}

void GameRun::begin() {
    state_ = {};
    state_.own_loadout = starts_a_stage(rules_.boot.mode)
        && (rules_.boot.weapon > 0 || rules_.boot.option > 0);
    state_.loadout_pending = state_.own_loadout && !ship_is_ready(machine_);
    state_.in_intro = rules_.boot.mode == StartMode::kIntro;
    state_.logo_pending = state_.in_intro && rules_.show_logo;
    stage_began_ = false;
}

void GameRun::begin_title() {
    state_ = {};
    stage_began_ = false;
}

void GameRun::apply_flags(std::uint8_t flags) {
    state_.flags = flags;
    if (ship_size_ != kShipHalf) {
        return; // a changed game with something else at this place
    }
    const std::uint8_t half = (flags & kRunSmallShip) != 0u ? kSmallShipHalf : kShipHalf;
    machine_.prg[game_info().hitboxes[0] - kShipWidthBefore] = half;
    machine_.prg[game_info().hitboxes[0] - kShipHeightBefore] = half;
}

bool GameRun::play(std::uint8_t buttons, std::uint8_t flags, const std::function<void()>& after_block) {
    machine_.controller_state = buttons;
    if (flags != state_.flags) {
        apply_flags(flags);
    }
    // Keep the lives on while the setting is on, and clear them once when it goes off.
    // Otherwise leave them to the game's own hidden code.
    const bool infinite = (flags & kRunInfiniteLives) != 0u;
    if (infinite || state_.lives_forced) {
        set_infinite_lives(machine_, infinite);
        state_.lives_forced = infinite;
    }
    // The demo repeats recorded buttons, so it keeps the timing they were made for.
    const bool demo = (machine_.ram[game::kDemoState] & 0x80u) != 0u;
    machine_.no_slowdown = (flags & kRunNoSlowdown) != 0u && !demo;
    const int quarters = demo ? 4 : (flags & kRunBullets50) != 0u ? 2 : (flags & kRunBullets75) != 0u ? 3 : 4;
    const bool active = machine_.ram[game::kGameActive] != 0u && machine_.ram[game::kPaused] == 0u;
    std::unique_ptr<SlowShots> slow;
    if (quarters < 4 && active) {
        slow = std::make_unique<SlowShots>(machine_, quarters);
    }

    const std::uint32_t frame = machine_.frame;
    while (machine_.frame == frame && machine_.frame < machine_.frame_limit) {
        state_.in_intro = state_.in_intro && !finish_intro(machine_, rules_.boot, state_.logo_pending);
        run_block(machine_);
        if (after_block) {
            after_block();
        }
    }
    if (slow != nullptr) {
        slow->finish();
    }
    if (state_.loadout_pending && ship_is_ready(machine_)) {
        state_.loadout_pending = false;
        take_loadout(machine_, rules_.boot);
    }
    keep_loadout();
    watch_stage();
    if (rules_.boot.mode == StartMode::kBossRush && active && !rush_is_over(machine_)) {
        ++state_.rush_frames;
    }
    return machine_.frame != frame;
}

void GameRun::keep_loadout() {
    constexpr std::uint8_t kExploding = 1u;
    const std::uint8_t type = machine_.ram[game::kShipType];
    if (state_.own_loadout && !state_.loadout_pending && state_.ship_lost && type == 0u
        && machine_.ram[game::kGameActive] != 0u) {
        take_loadout(machine_, rules_.boot);
    }
    state_.ship_lost = type == kExploding;
}

// The first commands of a stage load its map, which takes a few frames.
void GameRun::watch_stage() {
    constexpr int kFirstCommands = 8; // bytes
    stage_began_ = false;
    if (machine_.ram[game::kGameActive] == 0u) {
        return;
    }
    const int at = machine_.ram[game::kScriptPtr] + machine_.ram[game::kScriptPtr + 1u] * 0x100;
    int stage = 0;
    for (const StagePart& part : game_info().parts) {
        if (part.stage != stage) { // the first part of each stage
            stage = part.stage;
            if (at >= part.script && at < part.script + kFirstCommands && state_.stage != part.script) {
                state_.stage = part.script;
                stage_began_ = true;
            }
        }
    }
}

template <class Visit>
void GameRun::visit(State& state, const Visit& visit) {
    visit(state.loadout_pending);
    visit(state.own_loadout);
    visit(state.ship_lost);
    visit(state.in_intro);
    visit(state.logo_pending);
    visit(state.lives_forced);
    visit(state.flags);
    visit(state.rush_frames);
    visit(state.stage);
}

GameRun::Snapshot GameRun::save() const {
    Snapshot result = machine_.save_state();
    State state = state_;
    visit(state, [&result](auto& value) {
        const auto number = static_cast<std::uint32_t>(value);
        for (unsigned byte = 0; byte < 4u; ++byte) {
            result.push_back(static_cast<std::uint8_t>(number >> (8u * byte)));
        }
    });
    return result;
}

bool GameRun::load(const Snapshot& snapshot) {
    constexpr std::size_t kStateBytes = 9u * 4u;
    if (snapshot.size() < kStateBytes) {
        return false;
    }
    const std::uint8_t track = machine_.music_track;
    const std::uint32_t starts = machine_.music_starts;
    const std::size_t machine_bytes = snapshot.size() - kStateBytes;
    if (!machine_.load_state(snapshot.data(), machine_bytes)) {
        return false;
    }
    // The same music goes on instead of starting again.
    machine_.music_starts = machine_.music_track == track ? starts : starts + 1u;
    std::size_t at = machine_bytes;
    visit(state_, [&](auto& value) {
        std::uint32_t number = 0;
        for (unsigned byte = 0; byte < 4u; ++byte) {
            number |= static_cast<std::uint32_t>(snapshot[at++]) << (8u * byte);
        }
        value = static_cast<std::remove_reference_t<decltype(value)>>(number);
    });
    apply_flags(state_.flags);
    stage_began_ = false;
    return true;
}

void Recording::add(std::uint8_t buttons, std::uint8_t flags) {
    if (input.empty() || input.back().buttons != buttons || input.back().flags != flags) {
        input.push_back({buttons, flags, 0u});
    }
    ++input.back().frames;
    ++frames;
}

void Recording::cut(std::uint32_t length) {
    while (frames > length) {
        const std::uint32_t less = std::min(frames - length, input.back().frames);
        input.back().frames -= less;
        frames -= less;
        if (input.back().frames == 0u) {
            input.pop_back();
        }
    }
}

bool ReplayReader::next(std::uint8_t& buttons, std::uint8_t& flags) {
    while (at_ < recording_.input.size() && used_ == recording_.input[at_].frames) {
        ++at_;
        used_ = 0;
    }
    if (at_ == recording_.input.size()) {
        return false;
    }
    buttons = recording_.input[at_].buttons;
    flags = recording_.input[at_].flags;
    ++used_;
    ++done_;
    return true;
}

int ReplayReader::percent() const {
    return static_cast<int>(static_cast<std::uint64_t>(done_) * 100u / std::max(recording_.frames, 1u));
}

void RewindBuffer::add(const GameRun& run, std::uint32_t recorded_frames) {
    if (count_++ % kEvery != 0u) {
        return;
    }
    if (moments_.size() == kMost) {
        moments_.pop_front();
    }
    moments_.push_back({run.save(), recorded_frames});
}

bool RewindBuffer::back(GameRun::Snapshot& snapshot, std::uint32_t& recorded_frames) {
    if (moments_.empty()) {
        return false;
    }
    snapshot = moments_.back().snapshot;
    recorded_frames = moments_.back().recorded_frames;
    if (moments_.size() > 1u) {
        moments_.pop_back();
    }
    count_ = 0;
    return true;
}

void RewindBuffer::clear() {
    moments_.clear();
    count_ = 0;
}

float RewindBuffer::level() const {
    return static_cast<float>(moments_.size()) / static_cast<float>(kMost);
}

bool save_game(const std::string& path, const std::string& game, const SavedGame& saved) {
    Writer out;
    out.number(kFileMark);
    out.number(kFileVersion);
    out.text(game);
    out.text(saved.title);
    out.number(saved.assisted ? 1u : 0u);
    RunRules rules = saved.recording.rules;
    out.number(static_cast<std::uint32_t>(rules.boot.mode));
    out.number(rules.boot.random);
    out.number((rules.enemy_00 ? 1u : 0u) | (rules.enemy_3e ? 2u : 0u) | (rules.show_logo ? 4u : 0u));
    visit_rules(rules, [&out](int& value) { out.number(static_cast<std::uint32_t>(value)); });
    out.bytes(saved.recording.start.data(), saved.recording.start.size());
    out.number(static_cast<std::uint32_t>(saved.recording.input.size()));
    for (const Recording::Input& input : saved.recording.input) {
        out.number(input.buttons | (static_cast<std::uint32_t>(input.flags) << 8u));
        out.number(input.frames);
    }
    // A new file first: the old one stays if the console is turned off in between.
    const std::string part = path + ".new";
    std::FILE* const file = std::fopen(part.c_str(), "wb");
    if (file == nullptr) {
        return false;
    }
    const bool written = std::fwrite(out.data.data(), 1, out.data.size(), file) == out.data.size();
    if (std::fclose(file) != 0 || !written) {
        std::remove(part.c_str());
        return false;
    }
    std::remove(path.c_str()); // the Switch does not replace files
    return std::rename(part.c_str(), path.c_str()) == 0;
}

bool load_game(const std::string& path, const std::string& game, SavedGame& saved, bool title_only) {
    std::FILE* const file = std::fopen(path.c_str(), "rb");
    if (file == nullptr) {
        return false;
    }
    constexpr std::size_t kLargest = 16u * 1024u * 1024u;
    constexpr std::size_t kTitleBytes = 512u;
    std::vector<std::uint8_t> data;
    std::array<std::uint8_t, 4096> block{};
    std::size_t count = 0;
    while (data.size() < (title_only ? kTitleBytes : kLargest)
           && (count = std::fread(block.data(), 1, block.size(), file)) > 0u) {
        data.insert(data.end(), block.begin(), block.begin() + static_cast<std::ptrdiff_t>(count));
    }
    std::fclose(file);
    Reader in(data);
    if (in.number() != kFileMark || in.number() != kFileVersion || in.text() != game || !in.good) {
        return false;
    }
    SavedGame result;
    result.title = in.text();
    result.assisted = in.number() != 0u;
    if (!in.good) {
        return false;
    }
    if (title_only) {
        saved = std::move(result);
        return true;
    }
    RunRules& rules = result.recording.rules;
    rules.boot.mode = static_cast<StartMode>(std::min(in.number(), static_cast<std::uint32_t>(StartMode::kCount)));
    rules.boot.random = in.number();
    const std::uint32_t bits = in.number();
    rules.enemy_00 = (bits & 1u) != 0u;
    rules.enemy_3e = (bits & 2u) != 0u;
    rules.show_logo = (bits & 4u) != 0u;
    visit_rules(rules, [&in](int& value) { value = static_cast<int>(in.number()); });
    result.recording.start = in.bytes();
    const std::uint32_t changes = in.number();
    for (std::uint32_t i = 0; i < changes && in.good; ++i) {
        const std::uint32_t both = in.number();
        const std::uint32_t frames = in.number();
        result.recording.input.push_back({static_cast<std::uint8_t>(both & 0xFFu),
                                          static_cast<std::uint8_t>((both >> 8u) & 0xFFu), frames});
        result.recording.frames += frames;
    }
    if (!in.good || !in_range(rules)) {
        return false;
    }
    saved = std::move(result);
    return true;
}

std::string time_text(std::uint32_t frames) {
    constexpr std::uint32_t kPerSecond = 60u;
    char text[24];
    std::snprintf(text, sizeof(text), "%u:%02u.%02u", frames / kPerSecond / 60u,
                  frames / kPerSecond % 60u, frames % kPerSecond * 100u / kPerSecond);
    return text;
}

std::string describe_run(const Machine& machine, const RunRules& rules) {
    const StartMode mode = rules.boot.mode;
    std::string text = mode == StartMode::kBossPractice ? std::string(boss_name(rules.boot.boss))
        : mode == StartMode::kRandom ? "RANDOM " + random_code_text(rules.boot.random)
        : mode == StartMode::kNormal ? stage_name(rules.boot.stage) : start_mode_name(mode);
    std::array<unsigned, 4> clock{};
    for (std::size_t digit = 0; digit < clock.size(); ++digit) {
        clock[digit] = static_cast<unsigned>(machine.ram[kClock + digit] - kDigitTile) % 10u;
    }
    char time[16];
    std::snprintf(time, sizeof(time), "%u%u:%u%u", clock[0], clock[1], clock[2], clock[3]);
    return text + "  " + time;
}

} // namespace recca::platform
