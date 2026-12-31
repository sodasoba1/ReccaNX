#include "audio/nsf.hpp"
#include "platform/boot.hpp"
#include "platform/file_picker.hpp"
#include "platform/input.hpp"
#include "platform/game_state.hpp"
#include "platform/music.hpp"
#include "platform/overlay.hpp"
#include "platform/rom.hpp"
#include "platform/rom_data.hpp"
#include "video/chr_sheet.hpp"
#include "platform/sha256.hpp"
#include "runtime/dispatch.hpp"
#include "runtime/machine.hpp"
#include "video/renderer.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace {

using recca::platform::Button;
using recca::platform::BrowserEntry;
using recca::platform::Digest;
using recca::platform::InputState;
using recca::platform::RomBrowser;
using recca::platform::RomImage;
using recca::platform::RomLoadError;
using recca::platform::kRomChrSize;
using recca::platform::kRomPrgSize;
using recca::platform::u8;

int failures = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "test_platform: %s\n", message);
        ++failures;
    }
}

void test_sha256() {
    const std::string empty;
    check(recca::platform::hex_digest(recca::platform::sha256(nullptr, 0))
              == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855",
          "SHA-256 of empty input");
    check(empty.empty(), "empty string stays empty");
    const std::string abc = "abc";
    check(recca::platform::hex_digest(recca::platform::sha256(
              reinterpret_cast<const u8*>(abc.data()), abc.size()))
              == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
          "SHA-256 of abc");
    const std::string two_blocks = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    check(recca::platform::hex_digest(recca::platform::sha256(
              reinterpret_cast<const u8*>(two_blocks.data()), two_blocks.size()))
              == "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1",
          "SHA-256 of two-block message");
    const std::vector<u8> million(1000000u, static_cast<u8>('a'));
    check(recca::platform::hex_digest(recca::platform::sha256(million))
              == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0",
          "SHA-256 of one million a");
    const Digest digest = recca::platform::sha256(million);
    check(digest.size() == 32u, "digest size");
}

std::vector<u8> make_synthetic_rom() {
    std::vector<u8> bytes(16u + kRomPrgSize + kRomChrSize, 0u);
    const u8 header[16] = {0x4E, 0x45, 0x53, 0x1A, 0x08, 0x10, 0x40, 0x08,
                           0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01};
    std::memcpy(bytes.data(), header, sizeof(header));
    for (std::size_t i = 0; i < kRomPrgSize; ++i) {
        bytes[16u + i] = static_cast<u8>((i * 7u + 3u) & 0xFFu);
    }
    for (std::size_t i = 0; i < kRomChrSize; ++i) {
        bytes[16u + kRomPrgSize + i] = static_cast<u8>((i * 11u + 5u) & 0xFFu);
    }
    return bytes;
}

void test_rom_loader() {
    const std::vector<u8> synthetic = make_synthetic_rom();

    RomImage image;
    std::string detail;
    check(recca::platform::extract_rom(synthetic, image, &detail) == RomLoadError::kNone,
          "synthetic iNES header extracts");
    check(image.prg[0] == 3u && image.prg[1] == 10u, "synthetic PRG start");
    check(image.prg[kRomPrgSize - 1u]
              == static_cast<u8>(((kRomPrgSize - 1u) * 7u + 3u) & 0xFFu),
          "synthetic PRG end");
    check(image.chr[0] == 5u && image.chr[1] == 16u, "synthetic CHR start");
    check(image.chr[kRomChrSize - 1u]
              == static_cast<u8>(((kRomChrSize - 1u) * 11u + 5u) & 0xFFu),
          "synthetic CHR end");

    RomImage unused;
    check(recca::platform::parse_rom(synthetic, unused, &detail)
              == RomLoadError::kHashMismatch,
          "wrong hash is rejected");
    check(detail.find("SHA-256") != std::string::npos, "hash error has detail");

    std::vector<u8> bad_magic = synthetic;
    bad_magic[0] = 'X';
    check(recca::platform::parse_rom(bad_magic, unused, &detail) == RomLoadError::kNotInes,
          "bad magic is rejected");
    check(recca::platform::extract_rom(bad_magic, unused, &detail) == RomLoadError::kNotInes,
          "extract rejects bad magic");

    std::vector<u8> wrong_mapper = synthetic;
    wrong_mapper[6] = 0x30;
    check(recca::platform::extract_rom(wrong_mapper, unused, &detail)
              == RomLoadError::kUnsupportedMapper,
          "mapper other than 4 is rejected");

    std::vector<u8> wrong_banks = synthetic;
    wrong_banks[4] = 0x10;
    check(recca::platform::extract_rom(wrong_banks, unused, &detail)
              == RomLoadError::kUnexpectedSize,
          "wrong PRG bank count is rejected");

    std::vector<u8> short_file = synthetic;
    short_file.pop_back();
    check(recca::platform::extract_rom(short_file, unused, &detail)
              == RomLoadError::kUnexpectedSize,
          "wrong file size is rejected");
    check(std::strlen(recca::platform::rom_error_text(RomLoadError::kNone)) > 0u,
          "error text is present");

    // A 512-byte trainer shifts PRG and CHR by 512 bytes.
    std::vector<u8> trainer_rom(16u, 0u);
    std::memcpy(trainer_rom.data(), synthetic.data(), 16u);
    trainer_rom[6] = static_cast<u8>(trainer_rom[6] | 0x04u);
    trainer_rom.insert(trainer_rom.end(), 512u, 0xAAu);
    trainer_rom.insert(trainer_rom.end(), synthetic.begin() + 16,
                       synthetic.end());
    RomImage trained;
    check(recca::platform::extract_rom(trainer_rom, trained, &detail)
              == RomLoadError::kNone,
          "trainer ROM extracts");
    check(trained.prg[0] == image.prg[0] && trained.chr[0] == image.chr[0],
          "trainer is skipped before PRG/CHR");

    check(recca::platform::load_rom("/nonexistent/recca_missing.nes", unused, &detail)
              == RomLoadError::kCannotOpen,
          "missing file reports kCannotOpen");
}

void test_real_rom(const std::string& path) {
    RomImage image;
    std::string detail;
    const RomLoadError error = recca::platform::load_rom(path, image, &detail);
    check(error == RomLoadError::kNone, "real Recca.nes passes SHA-256 and loads");
    if (error != RomLoadError::kNone) {
        std::fprintf(stderr, "test_platform: %s\n", detail.c_str());
        return;
    }
    // Bank 15 is fixed at $E000-$FFFF; the reset vector at $FFFC must be $FF96.
    const std::size_t bank15 = 15u * 0x2000u;
    check(image.prg[bank15 + 0x1FFCu] == 0x96u && image.prg[bank15 + 0x1FFDu] == 0xFFu,
          "real ROM reset vector is $FF96");
    bool prg_nonzero = false;
    bool chr_nonzero = false;
    for (u8 byte : image.prg) {
        if (byte != 0u) {
            prg_nonzero = true;
            break;
        }
    }
    for (u8 byte : image.chr) {
        if (byte != 0u) {
            chr_nonzero = true;
            break;
        }
    }
    check(prg_nonzero && chr_nonzero, "real ROM has PRG and CHR data");
}

void test_input() {
    InputState state;
    check(state.mask() == 0u, "input starts empty");
    struct Entry {
        Button button;
        u8 bit;
    };
    const Entry entries[] = {
        {Button::kA, 0x01u}, {Button::kB, 0x02u},
        {Button::kSelect, 0x04u}, {Button::kStart, 0x08u},
        {Button::kUp, 0x10u}, {Button::kDown, 0x20u},
        {Button::kLeft, 0x40u}, {Button::kRight, 0x80u},
    };
    for (const Entry& item : entries) {
        state.clear();
        state.set(item.button, true);
        check(state.mask() == item.bit, "button bit order matches NES shift order");
        check(state.pressed(item.button), "button reports pressed");
        state.set(item.button, false);
        check(state.mask() == 0u && !state.pressed(item.button), "button clears");
    }
    InputState left;
    left.set(Button::kA, true);
    left.set(Button::kRight, true);
    InputState right;
    right.set(Button::kB, true);
    right.set(Button::kLeft, true);
    left.merge(right);
    check(left.mask() == 0xC3u, "merge combines button masks");
    check(std::string(recca::platform::button_name(Button::kStart)) == "START",
          "button names");

    // On its side with the picture's top at the controller's left, left is up.
    using recca::platform::Turn;
    using recca::platform::turned_direction;
    check(turned_direction(Button::kLeft, Turn::kLeft) == Button::kUp, "turned left");
    check(turned_direction(Button::kRight, Turn::kRight) == Button::kUp, "turned right");
    for (const Entry& item : entries) {
        check(turned_direction(item.button, Turn::kOff) == item.button, "not turned");
        check(turned_direction(turned_direction(item.button, Turn::kLeft), Turn::kRight)
                  == item.button, "left and right turns cancel out");
    }
}

void test_file_picker() {
    namespace fs = std::filesystem;
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const fs::path base = fs::temp_directory_path()
        / ("recca_platform_test_" + std::to_string(stamp));
    std::error_code code;
    fs::create_directories(base / "sub_a", code);
    fs::create_directories(base / "sub_b", code);
    check(!code, "temp directories created");
    auto touch = [&base](const std::string& name, const std::string& text) {
        std::ofstream output(base / name, std::ios::binary);
        output << text;
    };
    touch("zeta.nes", "z");
    touch("Alpha.NES", "a");
    touch("readme.txt", "r");
    touch(".hidden.nes", "h");
    touch("sub_a/nested.nes", "n");

    std::vector<BrowserEntry> entries;
    std::string error;
    check(recca::platform::list_directory(base.string(), ".nes", entries, &error),
          "directory listing succeeds");
    check(entries.size() == 4u, "listing keeps directories and .nes files only");
    if (entries.size() == 4u) {
        check(entries[0].name == "sub_a" && entries[0].directory, "directories sorted first");
        check(entries[1].name == "sub_b" && entries[1].directory, "second directory");
        check(entries[2].name == "Alpha.NES" && !entries[2].directory, "case-insensitive .nes");
        check(entries[3].name == "zeta.nes" && !entries[3].directory, "files sorted");
    }

    RomBrowser browser(base.string());
    check(browser.size() == 4u, "browser loads start directory");
    check(browser.selected_index() == 0u && browser.selected() != nullptr
              && browser.selected()->name == "sub_a",
          "browser starts at first entry");
    browser.move(-1);
    check(browser.selected() != nullptr && browser.selected()->name == "zeta.nes",
          "move wraps backwards");
    browser.move(1);
    check(browser.selected() != nullptr && browser.selected()->name == "sub_a",
          "move wraps forwards");
    check(browser.selected_path() == (base / "sub_a").string(), "selected path joins directory");
    check(browser.has_entries(), "browser reports entries");

    check(browser.open(browser.selected_path(), &error), "open subdirectory");
    check(browser.size() == 1u && browser.selected() != nullptr
              && browser.selected()->name == "nested.nes",
          "subdirectory lists nested rom");
    check(browser.parent(), "parent returns to base");
    check(browser.directory() == base.string(), "parent directory path");
    check(browser.size() == 4u, "parent reloads entries");

    check(recca::platform::list_directory((base / "missing").string(), ".nes", entries, &error)
              == false,
          "missing directory fails");

    fs::remove_all(base, code);
    check(!code, "temp directory removed");
}

void test_rom_data(const std::string& rom_path) {
    namespace fs = std::filesystem;
    using namespace recca::platform;
    std::error_code code;
    const fs::path base = fs::temp_directory_path(code) / "recca_rom_data_test";
    fs::remove_all(base, code);
    fs::create_directories(base, code);
    const std::string data = (base / "recca_data").string();

    check(join_path("sdmc:/", "a") == "sdmc:/a", "join keeps a root slash");
    check(join_path("sdmc:/switch", "a") == "sdmc:/switch/a", "join adds a slash");
    check(find_rom((base / "Recca.nes").string(), base.string()).empty(), "no rom found");

    const auto image = std::make_unique<RomImage>();
    const auto loaded = std::make_unique<RomImage>();
    check(load_rom(rom_path, *image) == RomLoadError::kNone, "rom loads");
    fs::copy_file(rom_path, base / "other name.nes", code);
    std::ofstream(base / "a wrong size.nes") << "NES";
    check(find_rom((base / "Recca.nes").string(), base.string())
              == (base / "other name.nes").string(),
          "renamed rom is found by hash");

    check(!load_extracted_rom(data, *loaded), "nothing extracted yet");
    std::string detail;
    check(extract_rom_data(data, *image, &detail), "first extraction succeeds");
    check(load_extracted_rom(data, *loaded) && loaded->prg == image->prg
              && loaded->chr == image->chr,
          "extracted data equals the rom");
    const auto sheet = std::make_unique<recca::ChrRom>();
    check(recca::import_chr_sheet_file(chr_sheet_path(data), *sheet, &detail)
              && *sheet == image->chr,
          "extracted sprite sheet equals the rom");

    (*sheet)[0] = static_cast<std::uint8_t>((*sheet)[0] ^ 0xFFu);
    check(recca::export_chr_sheet_file(chr_sheet_path(data), *sheet), "sheet edited");
    fs::resize_file(fs::path(data) / "prg.bin", 100u, code);
    check(!load_extracted_rom(data, *loaded), "truncated data is rejected");
    check(extract_rom_data(data, *image), "extraction repairs the data");
    check(load_extracted_rom(data, *loaded), "repaired data loads");
    const auto kept = std::make_unique<recca::ChrRom>();
    check(recca::import_chr_sheet_file(chr_sheet_path(data), *kept) && *kept == *sheet,
          "extraction keeps an edited sprite sheet");
    fs::remove_all(base, code);
}

// Start each mode and compare with the same button presses on a machine that
// is watched all the time.
void test_start_modes(const std::string& rom_path) {
    using namespace recca::platform;
    const auto image = std::make_unique<RomImage>();
    check(load_rom(rom_path, *image, nullptr) == RomLoadError::kNone, "load ROM for start modes");

    HighScores scores{};
    scores.fill(0x21u);
    check(valid_high_scores(scores), "digit tiles are valid scores");
    const std::string score_path = (std::filesystem::temp_directory_path()
        / "recca_test_scores.bin").string();
    HighScores loaded{};
    check(save_high_scores(score_path, scores) && load_high_scores(score_path, loaded)
              && loaded == scores, "high scores roundtrip");
    std::error_code code;
    std::filesystem::remove(score_path, code);
    check(!load_high_scores(score_path, loaded), "missing score file");

    struct Case {
        StartMode mode;
        u8 cursor;
        u8 code;
        int stage;
    };
    const Case cases[] = {
        {StartMode::kNormal, 0, 0x00, 1},     {StartMode::kNormal, 0, 0x00, 12},
        {StartMode::kScoreAttack, 1, 0x00, 1}, {StartMode::kTimeAttack, 2, 0x00, 1},
        {StartMode::kZankiAttack, 0, 0x1F, 1}, {StartMode::kSoundTest, 0, 0x05, 1},
    };
    for (const Case& test : cases) {
        const auto booted = std::make_unique<recca::Machine>();
        const auto watched = std::make_unique<recca::Machine>();
        for (recca::Machine* machine : {booted.get(), watched.get()}) {
            machine->prg = image->prg;
            machine->chr = image->chr;
            machine->record_video = true;
        }
        const auto run = [&](std::uint32_t frame, u8 buttons) {
            watched->controller_state = buttons;
            while (watched->frame < frame) {
                recca::run_block(*watched);
            }
        };
        BootOptions options;
        options.mode = test.mode;
        options.stage = test.stage;
        boot_game(*booted, options, &scores);
        check(booted->record_video && booted->video_frame.events.empty(),
              "recording is back on after boot");
        check(read_high_scores(*booted, loaded) && loaded == scores, "scores are restored");

        watched->power_on();
        run(640u, 0);
        write_high_scores(*watched, scores);
        watched->ram[0x2F] = test.cursor;
        if (test.mode == StartMode::kNormal) {
            watched->ram[0x1B5] = static_cast<u8>(test.stage - 1);
        }
        run(660u, button_bit(Button::kStart));
        run(712u, test.code);
        check(booted->ram == watched->ram && booted->pc == watched->pc
                  && booted->video.vram == watched->video.vram,
              start_mode_name(test.mode));
    }
}

// The start modes that the original has no button code for.
void test_extra_modes(const std::string& rom_path) {
    using namespace recca::platform;
    const auto image = std::make_unique<RomImage>();
    check(load_rom(rom_path, *image, nullptr) == RomLoadError::kNone, "load ROM for extra modes");
    const auto boot = [&](const BootOptions& options) {
        auto machine = std::make_unique<recca::Machine>();
        machine->prg = image->prg;
        machine->chr = image->chr;
        boot_game(*machine, options, nullptr);
        return machine;
    };
    // Runs until the game asks for one of two songs; returns the frame, or 0.
    const auto wait_for_music = [](recca::Machine& machine, u8 first, u8 second,
                                   std::uint32_t frames) {
        const std::uint32_t end = machine.frame + frames;
        while (machine.frame < end) {
            recca::run_block(machine);
            if (machine.ram[0] == first || machine.ram[0] == second) {
                return machine.frame;
            }
        }
        return std::uint32_t{0};
    };

    constexpr u8 kBossMusic = 11u;
    constexpr u8 kFinalBossMusic = 12u;
    constexpr u8 kTitleMusic = 2u;
    BootOptions options;
    options.mode = StartMode::kBossPractice;
    for (options.boss = 1; options.boss <= kBossCount; ++options.boss) {
        const auto machine = boot(options);
        // One caller on the script stack, so the fight returns to the next stage.
        check(machine->ram[0x73] == 1u, "script stack depth");
        const u8 music = options.boss == kBossCount ? kFinalBossMusic : kBossMusic;
        check(wait_for_music(*machine, music, music, 120u) != 0u, boss_name(options.boss));
    }

    options.mode = StartMode::kLogoScreen;
    const auto logos = boot(options);
    check(logos->pc == 0xD4C7u, "the logo screen starts");
    check(wait_for_music(*logos, kTitleMusic, kTitleMusic, 1200u) > 1200u,
          "the logo screen plays and goes on to the title");

    // The same screen, put after an intro that plays normally.
    options.mode = StartMode::kIntro;
    options.time_limit = kTimeLimitSteps - 1;
    const auto intro = boot(options);
    bool show_logo = true;
    while (!finish_intro(*intro, options, show_logo)) {
        recca::run_block(*intro);
    }
    check(!show_logo && wait_for_music(*intro, kTitleMusic, kTitleMusic, 1200u) > 1200u,
          "the logo screen follows the intro");
    check(intro->ram[0x07FB] == 6u && intro->ram[0x07FC] == 0x29u,
          "the score goal is set after the intro");
    check(time_limit_score(0) == 100 && time_limit_score(kDefaultTimeLimit) == 10000
              && time_limit_score(kTimeLimitSteps - 1) == 9000000,
          "score goals");

    const auto machine = std::make_unique<recca::Machine>();
    machine->prg = image->prg;
    place_unused_enemies(*machine, image->prg, true, true);
    check(machine->prg[0x11843] == 0x00u && machine->prg[0x1184B] == 0x3Eu,
          "both unused enemies are placed");
    place_unused_enemies(*machine, image->prg, false, true);
    check(machine->prg[0x11843] == image->prg[0x11843] && machine->prg[0x1184B] == 0x3Eu,
          "one unused enemy is removed");
    place_unused_enemies(*machine, image->prg, false, false);
    check(machine->prg == image->prg, "both unused enemies are removed");

    // The menu's pictures show something: a black screen with the ship and the
    // status lines has far fewer lit pixels.
    const auto lit_pixels = [&](const BootOptions& wanted) {
        const auto framebuffer = std::make_unique<recca::Framebuffer>();
        recca::render_frame(make_preview(image->prg, image->chr, wanted), image->chr,
                            *framebuffer);
        return std::count_if(framebuffer->begin(), framebuffer->end(),
                             [](auto color) { return (color & 0x3Fu) != 0x0Fu; });
    };
    options.mode = StartMode::kBossPractice;
    for (const int boss : {1, 5, kBossCount}) {
        options.boss = boss;
        check(lit_pixels(options) > 2500, "boss picture");
    }
    options.mode = StartMode::kNormal;
    options.stage = 2;
    check(lit_pixels(options) > 2500, "stage picture");
}

// Music and sound effects have their own loudness.
void test_sound_groups(const std::string& rom_path) {
    using namespace recca::platform;
    const auto image = std::make_unique<RomImage>();
    check(load_rom(rom_path, *image, nullptr) == RomLoadError::kNone, "load ROM for sound");
    // The ending waits for RESET, which leads to the second quest.
    {
        BootOptions ending;
        ending.mode = StartMode::kNormal;
        ending.stage = 12;
        const auto machine = std::make_unique<recca::Machine>();
        machine->prg = image->prg;
        machine->chr = image->chr;
        boot_game(*machine, ending, nullptr);
        check(!waits_for_reset(*machine), "not before the ending");
        const std::uint32_t last = machine->frame + 20000u;
        while (machine->frame < last && !waits_for_reset(*machine)) {
            recca::run_block(*machine);
            if (machine->apu.pending_samples() > 10000u) {
                (void)machine->apu.take_samples();
            }
        }
        check(waits_for_reset(*machine), "TO BE CONTINUED waits for RESET");
        HighScores before{};
        HighScores after{};
        machine->ram[0x7F4] = 0x25u;
        check(read_high_scores(*machine, before), "scores at the end");
        reset_to_title(*machine);
        check(!waits_for_reset(*machine) && machine->ram[0x1B5] == 4u
                  && read_high_scores(*machine, after) && before == after,
              "RESET keeps the stage and the scores");
        const auto press = [&machine](u8 buttons, std::uint32_t frames) {
            machine->controller_state = buttons;
            for (const std::uint32_t end = machine->frame + frames; machine->frame < end;) {
                recca::run_block(*machine);
            }
        };
        press(button_bit(Button::kStart), 20u);
        press(0, 400u);
        const int script = machine->ram[0x6F] + machine->ram[0x70] * 0x100;
        check(script >= 0xAE45 && script < 0xB000, "NORMAL GAME starts with area 1");
    }

    // The loudness of two seconds of stage 1 while firing.
    const auto energy = [&](double music, double effects) {
        const auto machine = std::make_unique<recca::Machine>();
        machine->prg = image->prg;
        machine->chr = image->chr;
        machine->audio_enabled = true;
        boot_game(*machine, BootOptions{}, nullptr);
        machine->apu.set_gains(music, effects);
        const std::uint32_t start = machine->frame + 300u;
        while (machine->frame < start + 120u) {
            machine->controller_state =
                machine->frame / 8u % 2u == 0u ? button_bit(Button::kB) : u8{0};
            recca::run_block(*machine);
            if (machine->frame < start) {
                (void)machine->apu.take_samples();
            }
        }
        double sum = 0.0;
        for (const float sample : machine->apu.take_samples()) {
            sum += static_cast<double>(sample) * static_cast<double>(sample);
        }
        return sum;
    };
    const double both = energy(1.0, 1.0);
    const double music = energy(1.0, 0.0);
    const double effects = energy(0.0, 1.0);
    std::printf("sound groups: both=%.2f music=%.2f effects=%.2f\n", both, music, effects);
    check(energy(0.0, 0.0) < both / 1000.0, "both groups muted");
    check(music > both / 20.0 && music < both, "music alone");
    check(effects > both / 50.0 && effects < both, "sound effects alone");
}

// Loudness of every 10 ms of a mono signal.
std::vector<double> envelope(const std::vector<float>& samples) {
    constexpr std::size_t kWindow = 480;
    std::vector<double> result;
    for (std::size_t start = 0; start + kWindow <= samples.size(); start += kWindow) {
        double sum = 0.0;
        for (std::size_t i = start; i < start + kWindow; ++i) {
            sum += static_cast<double>(samples[i]) * static_cast<double>(samples[i]);
        }
        result.push_back(std::sqrt(sum / static_cast<double>(kWindow)));
    }
    return result;
}

double correlation(const std::vector<double>& a, const std::vector<double>& b) {
    const std::size_t count = std::min(a.size(), b.size());
    double mean_a = 0.0;
    double mean_b = 0.0;
    for (std::size_t i = 0; i < count; ++i) {
        mean_a += a[i] / static_cast<double>(count);
        mean_b += b[i] / static_cast<double>(count);
    }
    double both = 0.0;
    double square_a = 0.0;
    double square_b = 0.0;
    for (std::size_t i = 0; i < count; ++i) {
        both += (a[i] - mean_a) * (b[i] - mean_b);
        square_a += (a[i] - mean_a) * (a[i] - mean_a);
        square_b += (b[i] - mean_b) * (b[i] - mean_b);
    }
    return both / std::sqrt(square_a * square_b);
}

// Runs the game's sound driver on the interpreter and notes its sound chip writes.
class DriverBus : public recca::CpuBus {
public:
    explicit DriverBus(const recca::platform::PrgRom& prg) : prg_(prg) {}

    u8 read(recca::u16 addr) override {
        if (addr < 0x2000u) {
            return ram[addr & 0x07FFu];
        }
        constexpr std::size_t kBanks[] = {6u, 7u, 14u, 15u};
        return addr < 0x8000u
            ? u8{0} : prg_[kBanks[(addr - 0x8000u) / 0x2000u] * 0x2000u + addr % 0x2000u];
    }
    void write(recca::u16 addr, u8 value) override {
        if (addr < 0x2000u) {
            ram[addr & 0x07FFu] = value;
        } else {
            writes.emplace_back(addr, value);
        }
    }

    std::array<u8, 0x0800> ram{};
    std::vector<std::pair<recca::u16, u8>> writes;

private:
    const recca::platform::PrgRom& prg_;
};

// The game's own sound driver as an NSF file.  Song 1 is track 0.
std::vector<u8> game_nsf(const recca::platform::RomImage& image) {
    std::vector<u8> nsf(recca::NsfHeader::kSize, 0u);
    std::copy_n("NESM\x1A\x01", 6, nsf.begin());
    nsf[0x06] = 40u; // songs
    nsf[0x07] = 1u;
    nsf[0x09] = 0x80u; // load $8000
    nsf[0x0A] = 0x95u; // init $FE95, an empty area
    nsf[0x0B] = 0xFEu;
    nsf[0x0C] = 0x25u; // play $CB25
    nsf[0x0D] = 0xCBu;
    for (const std::size_t bank : {6u, 7u, 14u, 15u}) {
        const auto start = image.prg.begin() + static_cast<std::ptrdiff_t>(bank * 0x2000u);
        nsf.insert(nsf.end(), start, start + 0x2000);
    }
    // PHA; JSR $CFBF (reset the driver); PLA; STA $00 (request the track); RTS
    const u8 init[] = {0x48u, 0x20u, 0xBFu, 0xCFu, 0x68u, 0x85u, 0x00u, 0x60u};
    std::copy(std::begin(init), std::end(init),
              nsf.begin() + static_cast<std::ptrdiff_t>(recca::NsfHeader::kSize + 0x7E95u));
    return nsf;
}

// The interpreter must play a track like the recompiled game does.
void test_nsf_against_game(const std::string& rom_path) {
    using namespace recca::platform;
    const auto image = std::make_unique<RomImage>();
    check(load_rom(rom_path, *image, nullptr) == RomLoadError::kNone, "load ROM for NSF");
    std::vector<u8> nsf = game_nsf(*image);

    for (const u8 track : {u8{3}, u8{11}}) {
        const auto machine = std::make_unique<recca::Machine>();
        machine->prg = image->prg;
        machine->chr = image->chr;
        machine->audio_enabled = true;
        BootOptions options;
        options.mode = StartMode::kSoundTest;
        boot_game(*machine, options, nullptr);
        const auto run = [&](std::uint32_t frames) {
            const std::uint32_t end = machine->frame + frames;
            while (machine->frame < end) {
                recca::run_block(*machine);
            }
        };
        run(200u);
        (void)machine->apu.take_samples();
        const std::uint32_t starts = machine->music_starts;
        while (machine->pc != 0xCB25u) { // up to the next sound update
            recca::run_block(*machine);
        }
        DriverBus bus(image->prg);
        bus.ram = machine->ram; // both start from the same moment
        recca::Cpu6502 cpu(bus);
        machine->ram[0] = track;
        bus.ram[0] = track;
        machine->record_writes = true;
        machine->apu_writes.clear();
        run(600u);
        auto& writes = machine->apu_writes;
        writes.erase(std::remove_if(writes.begin(), writes.end(), [](const auto& write) {
            return write.addr == 0x4014u || write.addr == 0x4016u; // not the sound chip
        }), writes.end());
        while (bus.writes.size() < writes.size()) {
            constexpr recca::u16 kDone = 0x5000u;
            cpu.call(0xCB25u, kDone);
            while (cpu.pc != kDone && cpu.step() != 0u) {
            }
        }
        bool same = !writes.empty();
        std::size_t index = 0;
        for (const auto& write : writes) {
            // $4015 depends on a chip that the bus does not have.
            same = same && write.addr == bus.writes[index].first
                && (write.addr == 0x4015u || write.value == bus.writes[index].second);
            ++index;
        }
        check(same, "the interpreter runs the sound driver like the recompiled code");
        check(machine->music_track == track && machine->music_starts == starts + 1u,
              "the machine notes the track that starts");
        const std::vector<float> game = machine->apu.take_samples();

        // The file counts songs from 1, the game's tracks from 0.
        const auto player = recca::NsfPlayer::create(nsf, track + 1);
        check(player != nullptr, "NSF opens");
        std::vector<float> stereo(game.size() * 2u);
        check(player != nullptr && player->render(stereo.data(), game.size()), "NSF plays");
        std::vector<float> mono;
        for (std::size_t i = 0; i < game.size(); ++i) {
            mono.push_back(stereo[2u * i]);
        }
        // The game starts the track a frame or two later.
        double match = 0.0;
        for (std::ptrdiff_t lag = 0; lag <= 2400; lag += 80) {
            const std::vector<float> later(game.begin() + lag, game.end());
            match = std::max(match, correlation(envelope(later), envelope(mono)));
        }
        std::printf("NSF track %d: envelope correlation %.3f\n", track, match);
        check(match > 0.8, "NSF sounds like the game");
    }
    nsf[0] = 0u;
    check(recca::NsfPlayer::create(nsf, 1) == nullptr, "other files are refused");
    check(recca::NsfPlayer::create({}, 1) == nullptr, "an empty file is refused");
}

recca::platform::MusicRules random_rules(recca::platform::RandomMusic random) {
    recca::platform::MusicRules rules;
    rules.random = random;
    return rules;
}

// Random music, the user's choice and the original, in the order that a game asks.
void test_music_player(const std::string& rom_path) {
    using namespace recca::platform;
    const auto image = std::make_unique<RomImage>();
    if (load_rom(rom_path, *image) != RomLoadError::kNone) {
        return;
    }
    const int stage = track_index(3);
    const int game_over = track_index(14);
    MusicPlayer player;
    player.set_files(std::make_shared<const MusicLibrary>(
        "no such folder", std::vector<std::string>{"GONE.MP3"}));
    check(!player.follow(stage, 1u, {}, random_rules(RandomMusic::kOff)) && player.name() == "JETTER",
          "the original keeps its name");
    const auto follow = [&](const MusicChoice& choice, const MusicRules& random) {
        (void)player.follow(stage, 1u, choice, random);
        player.finish_opening();
        return player.follow(stage, 1u, choice, random);
    };
    check(!follow({"GONE.MP3", 1}, random_rules(RandomMusic::kOff)) && player.name() == "JETTER"
              && player.broken() == "GONE.MP3", "a missing file leaves the original");
    check(!follow({}, random_rules(RandomMusic::kFiles)),
          "random files that cannot be read leave the original");

    player.prepare_game_tracks(image->prg, image->chr);
    std::vector<std::string> names;
    bool audible = true;
    std::vector<float> samples;
    for (std::uint32_t starts = 2u; starts < 12u; ++starts) {
        if (player.follow(stage, starts, {}, random_rules(RandomMusic::kGameTracks))) {
            double energy = 0.0;
            for (int frame = 0; frame < 120; ++frame) {
                player.render(samples, 800u);
                for (const float sample : samples) {
                    energy += static_cast<double>(sample) * sample;
                }
            }
            audible = audible && energy > 1.0;
        }
        const std::string name = player.name();
        (void)player.follow(stage, starts, {}, random_rules(RandomMusic::kGameTracks));
        check(player.name() == name, "a random pick stays until the next start");
        check(names.empty() || names.back() != name, "no random track twice in a row");
        names.push_back(name);
    }
    check(audible, "random game tracks can be heard");
    check(!player.follow(game_over, 12u, {}, random_rules(RandomMusic::kBoth)) && player.name() == "OVER",
          "short pieces stay original");
    check(!player.follow(-1, 13u, {}, random_rules(RandomMusic::kBoth)) && player.name().empty(),
          "silence stays silent");
}

// Files that end while the game's track goes on, folders, favorites and the two buttons.
void test_music_goes_on(const std::string& rom_path) {
    using namespace recca::platform;
    const auto image = std::make_unique<RomImage>();
    if (load_rom(rom_path, *image) != RomLoadError::kNone) {
        return;
    }
    const std::filesystem::path folder =
        std::filesystem::temp_directory_path() / "recca_test_music";
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder / "short");
    constexpr u8 kShortSong = 19u; // "stage clear", which ends after some seconds
    std::vector<u8> nsf = game_nsf(*image);
    nsf[0x06] = kShortSong;
    nsf[0x07] = kShortSong;
    const auto write = [&](const char* name, std::size_t size) {
        std::ofstream(folder / name, std::ios::binary)
            .write(reinterpret_cast<const char*>(nsf.data()), static_cast<std::streamsize>(size));
    };
    write("short/a.nsf", nsf.size());
    write("short/b.nsf", nsf.size());
    write("broken.nsf", 10u);
    const auto files = std::make_shared<const MusicLibrary>(
        folder.string(), std::vector<std::string>{"short/a.nsf", "short/b.nsf", "broken.nsf"});
    const int stage = track_index(3);

    // Plays for some seconds and says which of them had sound, and which names.
    struct Played {
        std::vector<bool> sounds;
        std::set<std::string> names;
    };
    const auto play = [&](MusicPlayer& player, const MusicChoice& choice, const MusicRules& rules,
                          int seconds) {
        Played played;
        std::vector<float> samples;
        for (int second = 0; second < seconds; ++second) {
            bool sound = false;
            for (int frame = 0; frame < 60; ++frame) {
                (void)player.follow(stage, 1u, choice, rules);
                player.finish_opening();
                (void)player.render(samples, 800u);
                sound = sound || std::any_of(samples.begin(), samples.end(),
                                             [](float sample) { return std::fabs(sample) > 0.01f; });
            }
            played.sounds.push_back(sound);
            played.names.insert(player.name());
        }
        return played;
    };
    const auto sound_after = [](const Played& played, std::size_t second) {
        return std::count(played.sounds.begin() + static_cast<std::ptrdiff_t>(second),
                          played.sounds.end(), true);
    };
    constexpr int kSeconds = 40;
    {
        MusicPlayer player;
        player.set_files(files);
        const Played same = play(player, {"short/a.nsf", 0}, {}, kSeconds);
        check(sound_after(same, 0u) > 0 && sound_after(same, 20u) > 5,
              "a file that ends starts again");
        check(same.names.size() == 1u, "the same one");
    }
    MusicRules another;
    another.another = true;
    {
        MusicPlayer player;
        player.set_files(files);
        const Played next = play(player, {"short/a.nsf", 0}, another, kSeconds);
        check(sound_after(next, 20u) > 5 && next.names.size() == 2u,
              "or the next one in its folder plays");
    }
    {
        MusicPlayer player;
        player.set_files(files);
        const Played any = play(player, {"short/", 0}, another, kSeconds);
        check(sound_after(any, 0u) > 5 && any.names.count("JETTER") == 0u, "any file of a folder");
        check(any.names.count("broken") == 0u, "and only from there");
    }
    {
        MusicPlayer player;
        MusicRules favorites;
        favorites.random = RandomMusic::kFavorites;
        player.set_files(files);
        (void)player.follow(stage, 1u, {}, favorites);
        check(player.name() == "JETTER", "the original without favorites");
        player.set_favorites({"short/b.nsf"});
        (void)player.follow(stage, 1u, {}, favorites);
        check(player.name().rfind("b", 0) == 0u, "they play as soon as there is one");

        // The buttons work with any choice, and also over the original.
        (void)player.follow(stage, 2u, {}, {});
        check(player.name() == "JETTER", "the original");
        check(player.skip(1) && player.name().rfind("b", 0) == 0u, "forward to a favorite");
        check(player.follow(stage, 2u, {}, {}), "it plays on");
        check(player.skip(-1) && player.name() == "JETTER", "back to the original");
        check(!player.follow(stage, 2u, {}, {}), "with the game's own sound");
    }
    {
        MusicPlayer player;
        check(!player.skip(1), "nothing to skip outside a track");
        player.set_files(files);
        (void)play(player, {"broken.nsf", 0}, {}, 1);
        check(player.name() == "JETTER" && player.broken() == "broken.nsf",
              "a broken file leaves the original");
    }
    std::filesystem::remove_all(folder);
}

// Every part of a stage can be reached, with the ship as wanted and the ROM unchanged.
void test_practice(const std::string& rom_path) {
    using namespace recca::platform;
    const auto image = std::make_unique<RomImage>();
    if (load_rom(rom_path, *image) != RomLoadError::kNone) {
        return;
    }
    const auto start = [&](const BootOptions& options) {
        auto machine = std::make_unique<recca::Machine>();
        machine->prg = image->prg;
        machine->chr = image->chr;
        boot_game(*machine, options, nullptr);
        return machine;
    };
    BootOptions options;
    options.weapon = 3;
    options.weapon_level = 2;
    options.option = 5;
    for (const int stage : {1, 2, 5}) {
        options.stage = stage;
        check(part_count(stage) > 5, "a stage has parts");
        for (const int part : {1, part_count(stage)}) {
            options.part = part;
            const auto machine = start(options);
            const auto script = machine->ram[recca::game::kScriptPtr]
                + machine->ram[recca::game::kScriptPtr + 1u] * 0x100;
            check(stage_part(options) != nullptr && script == stage_part(options)->script,
                  "the script is at the part");
            check(machine->prg == image->prg, "the program is as before");
            check(machine->ram[recca::game::kMainWeapon] == 2u
                      && machine->ram[recca::game::kMainWeaponLevel] == 1u
                      && machine->ram[recca::game::kOptionType] == 4u
                      && (machine->ram[recca::game::kShipFlags + 2u] & 0x80u) != 0u,
                  "the ship has its weapons");
            check(machine->ram[recca::game::kGameActive] != 0u, "the game goes on");
        }
    }
    options.part = 99;
    check(stage_part(options) == nullptr, "a part that is not there");
    options.part = 1;
    check(part_count(kStageCount) == 0, "the ending has none");
    int frames = 0;
    options.part = part_count(options.stage);
    auto stopped = std::make_unique<recca::Machine>();
    stopped->prg = image->prg;
    stopped->chr = image->chr;
    boot_game(*stopped, options, nullptr, [&frames] { return ++frames < 10; });
    check(frames == 10 && stopped->prg == image->prg, "the way can be stopped");
    options.mode = StartMode::kBossPractice;
    options.boss = 10;
    const auto boss = start(options);
    check(boss->ram[recca::game::kMainWeapon] == 2u, "weapons for a boss, too");

    // Explosions reach the controller: fire at a boss and get hit.
    RumbleWatch rumble;
    int hits = 0;
    bool lost = false;
    set_infinite_lives(*boss, true);
    const std::uint32_t last = boss->frame + 1200u;
    std::uint32_t frame = boss->frame;
    boss->controller_state = 0x02u;
    while (boss->frame < last) {
        recca::run_block(*boss);
        rumble.look(*boss);
        if (boss->frame != frame) {
            frame = boss->frame;
            const RumbleWatch::Hit hit = rumble.take();
            hits += hit != RumbleWatch::Hit::kNone ? 1 : 0;
            lost = lost || hit == RumbleWatch::Hit::kShipLost;
        }
    }
    check(hits > 0 && lost, "a lost ship shakes the controller");

    char text[600];
    describe_game(*boss, text, sizeof(text));
    check(std::string(text).find("MiniBoss9Rammer") != std::string::npos
              || std::string(text).find("Stage4_Script") != std::string::npos,
          "names in the log");
    char small[8];
    describe_game(*boss, small, sizeof(small));
    check(std::string(small).size() == 7u, "a short buffer");
}

// The score and speed for the overlay, compared with a short game.
void test_game_status(const std::string& rom_path) {
    using namespace recca::platform;
    const auto image = std::make_unique<RomImage>();
    if (load_rom(rom_path, *image) != RomLoadError::kNone) {
        return;
    }
    const auto machine = std::make_unique<recca::Machine>();
    machine->prg = image->prg;
    machine->chr = image->chr;
    boot_game(*machine, BootOptions{}, nullptr);
    const auto run = [&](std::uint32_t frames, std::uint8_t buttons) {
        machine->controller_state = buttons;
        const std::uint32_t end = machine->frame + frames;
        while (machine->frame < end) {
            recca::run_block(*machine);
        }
    };
    constexpr std::uint8_t kSelect = 0x04u;
    run(200u, 0u);
    const std::string before = score_text(*machine);
    std::string speeds = std::to_string(ship_speed(*machine));
    for (int press = 0; press < 8; ++press) {
        run(3u, kSelect);
        run(12u, 0u);
        speeds += std::to_string(ship_speed(*machine));
    }
    check(speeds == "234321012", "SELECT changes the speed");
    check(before.size() == 7u && score_text(*machine) > before, "the score grows");
}

// Without the NES's slowdown the game logic runs in every frame, the sound of a frame
// keeps its length, and frames that are not busy stay as they were.
void test_no_slowdown(const std::string& rom_path) {
    using namespace recca::platform;
    const auto image = std::make_unique<RomImage>();
    if (load_rom(rom_path, *image) != RomLoadError::kNone) {
        return;
    }
    struct Result {
        int held = 0; // frames in which the logic did not run
        std::size_t fewest = 1u << 20u;
        std::size_t most = 0;
        std::vector<decltype(recca::Machine::ram)> memory;
    };
    const auto play = [&](bool no_slowdown) {
        constexpr std::size_t kLogicFrames = 0x52u; // counts them
        const auto machine = std::make_unique<recca::Machine>();
        machine->prg = image->prg;
        machine->chr = image->chr;
        boot_game(*machine, BootOptions{}, nullptr);
        machine->audio_enabled = true;
        machine->no_slowdown = no_slowdown;
        machine->slow_frames = 0;
        (void)machine->apu.take_samples();
        Result result;
        const std::uint32_t start = machine->frame;
        while (machine->frame < start + 3000u) {
            const std::uint32_t frame = machine->frame;
            const std::uint8_t before = machine->ram[kLogicFrames];
            set_infinite_lives(*machine, true);
            const std::uint32_t way = frame / 40u % 4u;
            machine->controller_state =
                static_cast<std::uint8_t>(1u | (way == 0u ? 0x40u : way == 2u ? 0x80u : 0u));
            while (machine->frame == frame) {
                recca::run_block(*machine);
            }
            result.held += machine->ram[kLogicFrames] == before ? 1 : 0;
            const std::size_t samples = machine->apu.take_samples().size();
            result.fewest = std::min(result.fewest, samples);
            result.most = std::max(result.most, samples);
            if (machine->slow_frames == 0u) {
                result.memory.push_back(machine->ram);
            }
        }
        return result;
    };
    const Result nes = play(false);
    const Result full = play(true);
    check(nes.held > 100, "the original slows down in stage 1");
    check(full.held == 0, "no slowdown: the logic runs in every frame");
    check(full.most - full.fewest <= 2u, "no slowdown: the sound keeps its length");
    check(!nes.memory.empty() && nes.memory == full.memory,
          "no slowdown: nothing changes before the first busy frame");
}

} // namespace

int main(int argc, char** argv) {
    test_sha256();
    test_rom_loader();
    test_input();
    test_file_picker();
    if (argc > 1) {
        test_real_rom(argv[1]);
        test_rom_data(argv[1]);
        test_start_modes(argv[1]);
        test_extra_modes(argv[1]);
        test_sound_groups(argv[1]);
        test_music_goes_on(argv[1]);
        test_practice(argv[1]);
        test_nsf_against_game(argv[1]);
        test_music_player(argv[1]);
        test_game_status(argv[1]);
        test_no_slowdown(argv[1]);
    }
    if (failures != 0) {
        std::fprintf(stderr, "test_platform: %d failure(s)\n", failures);
        return 1;
    }
    std::printf("test_platform: OK\n");
    return 0;
}
