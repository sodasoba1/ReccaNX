#ifndef RECCA_PLATFORM_APP_HPP
#define RECCA_PLATFORM_APP_HPP

#include <cstdint>
#include <functional>
#include <string>

namespace recca::platform {

enum class HelperThread {
    kPicture,  // draws each frame's picture
    kSound,    // calculates each frame's sound
    kPreviews, // makes the pictures in the menu, in no hurry
    kOutput,   // hands the sound to the device: may never be late
    kCount
};

// Frontend options shared by the desktop entry point (platform/desktop_main.cpp) and
// the Switch entry point (switch/main.cpp).
struct AppOptions {
    std::string rom_path;           // explicit ROM path; empty -> default or picker
    std::string default_rom_path;   // tried when rom_path is empty ("Recca.nes")
    std::string browser_directory;  // start directory for the built-in picker
    bool scan_rom_directory = false; // also accept any matching .nes in browser_directory
    std::string data_directory;     // first-run extraction folder; empty -> no extraction
    std::string settings_path;      // saved options menu settings; empty -> not saved
    std::string scores_path;        // saved high scores; empty -> not saved
    std::string saves_directory;    // for saved states, replays and records; empty -> none
    std::string palette_directory;  // .pal files for the menu; empty -> built-in ones only
    std::string music_directory;    // .nsf and .mp3 files that can replace the game's music
    std::string favorites_path;     // the jukebox's favorites; empty -> not saved
    std::string background_directory; // .png and .jpg files for the space around the game
    std::string startup_note;       // extra line for the top of the log
    std::string start_message;      // shown when the game starts; %BUTTONS% = the menu buttons
    std::string route_path;         // optional routes/*.txt input replay (checks)
    int scale = 3;                  // window scale for windowed mode
    bool fullscreen = false;
    bool audio = true;
    bool vsync = true;
    bool pace = true;               // 60 Hz frame limiter
    std::uint32_t max_frames = 0;   // 0 = run until quit
    bool stats = false;             // print timing stats at exit
    std::string screenshot_path;    // write the last rendered frame as PPM
    std::string log_path;           // optional test log file (Switch: next to NRO)
    std::string hd_pack_directory;  // optional hires.txt HD tile pack
    std::string chr_override_path;  // optional edited CHR sheet PNG
    bool no_flicker = false;        // draw all 64 sprites per scanline
    bool swapped_pad_names = false; // SDL calls the lower face button A, a Switch calls it B
    std::string filter;             // "nearest" or "linear"; empty -> saved setting
    // Runs on each helper thread as it starts, for example to choose a CPU core and a
    // priority.  Returns the core number for the log.
    std::function<int(HelperThread)> on_thread_start;
    // Waits until the screen starts to show the next picture.  Returns false when that
    // is not possible; after a few times the loop goes back to its own timing.
    std::function<bool()> wait_for_screen;
    // Runs before each picture is drawn, on the main thread.
    std::function<void()> before_drawing;
    // More about a late frame, for the log.
    std::function<std::string()> driver_report;
    // Shakes the controllers until the next call, 0..1 for the heavy and the light motor.
    // Returns a line for the log, or nothing.  Without this SDL does it.
    std::function<std::string(float heavy, float light)> vibrate;
    // Lets the user type a text and returns whether they finished; text has the old one and
    // guide says what it is for.  Without this the jukebox has no search.
    std::function<bool(std::string& text, const char* guide, int most_letters)> ask_text;
    // The size of the window at the start, instead of scale, when it has to fit a screen.
    std::function<void(int& width, int& height)> window_size;
};

// Run the SDL2 window/input/audio frontend.  Returns 0 on normal exit, 2 on a
// setup or ROM error.
int run_application(const AppOptions& options);

} // namespace recca::platform

#endif // RECCA_PLATFORM_APP_HPP
