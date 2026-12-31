cmake_minimum_required(VERSION 3.16)
project(recca_nx CXX)
enable_testing()

# The game's own code is made from your ROM and is not in this repository:
#   recca_kit --source build/game Recca.nes
#   cmake -S port -B build -DRECCA_GAME_DIR=build/game
set(RECCA_GAME_DIR "" CACHE PATH "Folder with the C++ files that the kit wrote")
file(GLOB RECCA_GAME_SOURCES CONFIGURE_DEPENDS ${RECCA_GAME_DIR}/*.cpp)
if(NOT RECCA_GAME_SOURCES)
    message(FATAL_ERROR "Set RECCA_GAME_DIR to the folder that 'recca_kit --source' wrote")
endif()

add_library(recca_port
    ${RECCA_GAME_SOURCES}
    ${CMAKE_CURRENT_SOURCE_DIR}/runtime/game_code.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/runtime/game_info.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/runtime/game_names.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/runtime/dispatch.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/runtime/machine.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/runtime/machine_state.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/runtime/trap.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/runtime/route.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/audio/apu.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/audio/cpu6502.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/audio/more_formats.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/audio/mp3.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/audio/nsf.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/audio/sound_chips.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/audio/sound_stage.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/video/ppu.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/video/palette.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/video/renderer.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/video/image.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/video/picture_file.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/video/scaler.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/video/chr_sheet.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/video/hd_pack.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/video/smoother.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/video/enhanced.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/sha256.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/rom.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/rom_data.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/input.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/file_picker.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/music.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/music_library.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/music_choice.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/paths.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/booklet.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/jukebox.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/manual_pages.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/jukebox_player.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/jukebox_page.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/sound_names.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/sound_wave.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/system_fonts.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/ui_parts.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/options.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/overlay.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/boot.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/game_run.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/random_game.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/records.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/game_state.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/hitboxes.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/canvas.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/background_writer.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/logger.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/screen_look.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/screens.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/ui_assets.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/ui_atlas.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/viewport.cpp
)
target_include_directories(recca_port PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(recca_port PUBLIC cxx_std_17)
find_package(Threads REQUIRED)
target_link_libraries(recca_port PUBLIC Threads::Threads)

# OGG, FLAC and tracker music, if their libraries are there
find_package(PkgConfig QUIET)
if(PKG_CONFIG_FOUND)
    pkg_check_modules(MORE_FORMATS QUIET IMPORTED_TARGET vorbisfile flac libmodplug)
endif()
if(MORE_FORMATS_FOUND)
    target_compile_definitions(recca_port PUBLIC RECCA_MORE_FORMATS)
    target_link_libraries(recca_port PUBLIC PkgConfig::MORE_FORMATS)
endif()

add_executable(recca_headless headless/main.cpp)
target_link_libraries(recca_headless PRIVATE recca_port)

add_executable(test_recomp_port tests/test_recomp_port.cpp)
target_link_libraries(test_recomp_port PRIVATE recca_port)

add_executable(test_video_renderer tests/test_video_renderer.cpp)
target_link_libraries(test_video_renderer PRIVATE recca_port)

add_executable(test_apu tests/test_apu.cpp)
target_link_libraries(test_apu PRIVATE recca_port)

add_executable(test_platform tests/test_platform.cpp)
target_link_libraries(test_platform PRIVATE recca_port)

add_executable(test_runs tests/test_runs.cpp)
target_link_libraries(test_runs PRIVATE recca_port)

add_executable(test_enhancements tests/test_enhancements.cpp)
target_link_libraries(test_enhancements PRIVATE recca_port)



# Optional SDL2 frontend (desktop).  The Switch build uses port/switch/Makefile
# and the same platform/ sources.
option(RECCA_BUILD_SDL_FRONTEND "Build the SDL2 frontend (recca) when SDL2 is found" ON)
if(RECCA_BUILD_SDL_FRONTEND)
    find_package(SDL2 QUIET)
    if(SDL2_FOUND)
        add_executable(recca
            ${CMAKE_CURRENT_SOURCE_DIR}/platform/desktop_main.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/platform/app.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/platform/audio_output.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/platform/canvas_renderer.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/platform/controls.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/platform/display.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/platform/preview.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/platform/worker.cpp)
        if(TARGET SDL2::SDL2)
            target_link_libraries(recca PRIVATE recca_port SDL2::SDL2)
        else()
            target_link_libraries(recca PRIVATE recca_port ${SDL2_LIBRARIES})
            target_include_directories(recca PRIVATE ${SDL2_INCLUDE_DIRS})
        endif()
        if(MSVC)
            target_compile_options(recca PRIVATE /W4 /WX)
        else()
            target_compile_options(recca PRIVATE -Wall -Wextra -Wpedantic -Werror)
        endif()
    else()
        message(STATUS "Recca: SDL2 not found; desktop frontend target 'recca' is skipped")
    endif()
endif()

if(MSVC)
    target_compile_options(recca_port PRIVATE /W4 /WX)
    target_compile_options(recca_headless PRIVATE /W4 /WX)
    target_compile_options(test_recomp_port PRIVATE /W4 /WX)
    target_compile_options(test_video_renderer PRIVATE /W4 /WX)
    target_compile_options(test_apu PRIVATE /W4 /WX)
    target_compile_options(test_platform PRIVATE /W4 /WX)
    target_compile_options(test_runs PRIVATE /W4 /WX)
    target_compile_options(test_enhancements PRIVATE /W4 /WX)
else()
    target_compile_options(recca_port PRIVATE -Wall -Wextra -Wpedantic -Werror)
    target_compile_options(recca_headless PRIVATE -Wall -Wextra -Wpedantic -Werror)
    target_compile_options(test_recomp_port PRIVATE -Wall -Wextra -Wpedantic -Werror)
    target_compile_options(test_video_renderer PRIVATE -Wall -Wextra -Wpedantic -Werror)
    target_compile_options(test_apu PRIVATE -Wall -Wextra -Wpedantic -Werror)
    target_compile_options(test_runs PRIVATE -Wall -Wextra -Wpedantic -Werror)
    target_compile_options(test_platform PRIVATE -Wall -Wextra -Wpedantic -Werror)
    target_compile_options(test_enhancements PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()

add_test(NAME recomp_port COMMAND test_recomp_port)
# The kit compiles the game with its own copy of this file.  If it differs, the game hangs.
add_test(NAME kit_layout COMMAND ${CMAKE_COMMAND} -E compare_files --ignore-eol
         ${CMAKE_CURRENT_SOURCE_DIR}/runtime/machine_layout.hpp
         ${CMAKE_CURRENT_SOURCE_DIR}/../kit/include/runtime/machine_layout.hpp)
add_test(NAME video_renderer COMMAND test_video_renderer)
add_test(NAME apu COMMAND test_apu)
add_test(NAME enhancements COMMAND test_enhancements)
set(RECCA_TEST_ROM "" CACHE FILEPATH "Your Recca.nes, for the tests that need it")
if(RECCA_TEST_ROM)
    add_test(NAME platform COMMAND test_platform ${RECCA_TEST_ROM})
    add_test(NAME runs COMMAND test_runs ${RECCA_TEST_ROM})
else()
    add_test(NAME platform COMMAND test_platform)
    add_test(NAME runs COMMAND test_runs)
endif()
