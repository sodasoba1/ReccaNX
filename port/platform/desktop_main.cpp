// Desktop entry point for the SDL2 Recca frontend.
#include "platform/app.hpp"

#include <cstdio>
#include <cstdlib>
#include <string>

namespace {

void usage() {
    std::fprintf(stderr,
        "usage: recca [rom.nes] [options]\n"
        "  --frames N          run N frames, then exit\n"
        "  --scale N           window scale for windowed mode (default 3)\n"
        "  --fullscreen        start in a fullscreen window\n"
        "  --no-audio          run without audio output\n"
        "  --no-vsync          do not request vsync from SDL\n"
        "  --turbo             disable the 60 Hz frame limiter\n"
        "  --stats             print frame timing at exit\n"
        "  --log FILE          write startup, menu and frame-state log to FILE\n"
        "  --screenshot FILE   write the last rendered frame as PPM\n"
        "  --dir DIR           start directory for the ROM picker\n"
        "  --data-dir DIR      extract ROM data to DIR on the first run and reuse it\n"
        "  --config FILE       load and save the options menu settings in FILE\n"
        "  --scores FILE       load and save the high scores in FILE\n"
        "  --music DIR         offer the .nsf and .mp3 files in DIR as music\n"
        "  --backgrounds DIR   offer the .png and .jpg files in DIR as backgrounds\n"
        "  --palettes DIR      offer the .pal files in DIR in the options menu\n"
        "  --route FILE        replay controller input from a routes/*.txt file\n"
        "  --hd-pack DIR       load hires.txt HD tile replacements from DIR\n"
        "  --chr-override FILE load an edited 512x1024 CHR sheet PNG\n"
        "  --no-flicker        draw all 64 sprites per scanline\n"
        "  --filter MODE       window scaling: nearest or linear\n"
        "  F1 or Tab           open the options menu\n");
}

bool parse_number(const char* text, long long& value) {
    if (text == nullptr || *text == '\0') {
        return false;
    }
    char* end = nullptr;
    const long long parsed = std::strtoll(text, &end, 10);
    if (end == text || *end != '\0') {
        return false;
    }
    value = parsed;
    return true;
}

} // namespace

int main(int argc, char** argv) {
    recca::platform::AppOptions options;
    options.default_rom_path = "Recca.nes";
    options.browser_directory = ".";
    options.scale = 3;
    std::string rom_path;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        long long number = 0;
        if (arg == "--help" || arg == "-h") {
            usage();
            return 0;
        } else if (arg == "--frames" && i + 1 < argc) {
            if (!parse_number(argv[++i], number) || number < 0) {
                usage();
                return 2;
            }
            options.max_frames = static_cast<std::uint32_t>(number);
        } else if (arg == "--scale" && i + 1 < argc) {
            if (!parse_number(argv[++i], number) || number < 1 || number > 16) {
                usage();
                return 2;
            }
            options.scale = static_cast<int>(number);
        } else if (arg == "--log" && i + 1 < argc) {
            options.log_path = argv[++i];
        } else if (arg == "--screenshot" && i + 1 < argc) {
            options.screenshot_path = argv[++i];
        } else if (arg == "--dir" && i + 1 < argc) {
            options.browser_directory = argv[++i];
        } else if (arg == "--data-dir" && i + 1 < argc) {
            options.data_directory = argv[++i];
        } else if (arg == "--config" && i + 1 < argc) {
            options.settings_path = argv[++i];
        } else if (arg == "--scores" && i + 1 < argc) {
            options.scores_path = argv[++i];
        } else if (arg == "--saves" && i + 1 < argc) {
            options.saves_directory = argv[++i];
        } else if (arg == "--music" && i + 1 < argc) {
            options.music_directory = argv[++i];
        } else if (arg == "--backgrounds" && i + 1 < argc) {
            options.background_directory = argv[++i];
        } else if (arg == "--palettes" && i + 1 < argc) {
            options.palette_directory = argv[++i];
        } else if (arg == "--route" && i + 1 < argc) {
            options.route_path = argv[++i];
        } else if (arg == "--hd-pack" && i + 1 < argc) {
            options.hd_pack_directory = argv[++i];
        } else if (arg == "--chr-override" && i + 1 < argc) {
            options.chr_override_path = argv[++i];
        } else if (arg == "--no-flicker") {
            options.no_flicker = true;
        } else if (arg == "--filter" && i + 1 < argc) {
            options.filter = argv[++i];
            if (options.filter != "nearest" && options.filter != "linear") {
                usage();
                return 2;
            }
        } else if (arg == "--fullscreen") {
            options.fullscreen = true;
        } else if (arg == "--no-audio") {
            options.audio = false;
        } else if (arg == "--no-vsync") {
            options.vsync = false;
        } else if (arg == "--turbo") {
            options.pace = false;
        } else if (arg == "--stats") {
            options.stats = true;
        } else if (!arg.empty() && arg[0] != '-' && rom_path.empty()) {
            rom_path = arg;
        } else {
            usage();
            return 2;
        }
    }
    options.rom_path = rom_path;
    return recca::platform::run_application(options);
}
