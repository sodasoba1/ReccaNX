# Recca NX

Play *Recca* (Summer Carnival '92, Famicom, Naxat Soft) as a native Nintendo Switch
program, made on your own PC from your own ROM.

There is no ROM and no game code in this repository. The kit reads the game from your ROM
and builds `recca.nro` for you.

![The game running on a Switch, with the overlay](docs/pictures/gameplay-1.jpg)

- [New in 1.2](#new-in-12)
- [Make your copy](#make-your-copy)
- [What it can do](#what-it-can-do)
- [Pictures](#pictures)
- [How the build works](#how-the-build-works)
- [How the game runs](#how-the-game-runs)
- [Build the kit yourself](#build-the-kit-yourself)
- [Why the manual is empty](#why-the-manual-is-empty)
- [License](#license)

## New in 1.2

- **Random game:** other enemies, stages, bosses, music and colors from a code of six letters
  and digits. The same code is the same game on every console, and there is one for each day.
- **Boss rush:** all 12 bosses in a row against the clock.
- **Retry, rewind and saves:** start again at once, go back up to 30 seconds with the right
  stick, and keep 8 saved states. Save a replay of a game and play on from its end.
- **Assists:** autofire, slower enemy shots and a small hit box, with their own best scores.
- **More music:** IT, XM, S3M, MOD and other tracker music, OGG, FLAC, and NSF files for the
  Konami VRC7.
- **Overlay:** ten frame styles, messages that you can move, resize and animate, and a picture
  of the whole screen while you change it.
- **The end of the first quest works:** START on TO BE CONTINUED goes on to the second quest.

[CHANGELOG.md](CHANGELOG.md) has the whole list, with the fixes, and what was new in 1.1.

## Make your copy

You need a Switch that runs homebrew, and your own clean dump of the Japanese Famicom game as
a `.nes` file of 262,160 bytes. Nothing has to be installed on the computer: each kit has its
own compiler and works offline.

**1. Download the kit for your computer** from the [releases page](../../releases) and unpack
all of it.

| Your computer | Kit |
|---|---|
| Windows 10 or 11, 64 bit | `ReccaNX-kit-windows-x64.zip` |
| Linux, Intel or AMD | `ReccaNX-kit-linux-x64.tar.gz` |
| Linux, ARM 64 bit | `ReccaNX-kit-linux-arm64.tar.gz` |
| Mac with an Apple chip, macOS 13 or later | `ReccaNX-kit-macos-arm64.tar.gz` |
| Mac with an Intel chip, macOS 13 or later | `ReccaNX-kit-macos-x64.tar.gz` |

**2. Run it.** It takes about a minute and ends with "Done".

*Windows:* drag your `.nes` file onto `Make ReccaNX.exe`. If Windows says that it does not know
the program, choose "More info" and "Run anyway": the kit is not signed.

*Linux:* put your `.nes` file into the folder of the kit, open a terminal there and enter

```sh
./"Make ReccaNX"
```

*macOS:* put your `.nes` file into the folder of the kit and open Terminal there. macOS blocks
downloaded programs that are not signed, and here that is the kit and its compiler. If you
trust it, the first line allows this one folder:

```sh
xattr -dr com.apple.quarantine .
./"Make ReccaNX"
```

The macOS kits are new and not tested on a Mac yet. Please report how it goes.

**3. Copy the folder `switch`** from `Copy to SD card` to the top of your SD card.

**4. Start Recca NX** from the Homebrew Menu. L or R opens the menu.

To update from an older version, do the same and copy over the old folder. Settings, scores and music stay.

![The kit at work](docs/pictures/kit.png)

![Recca NX in the list of homebrew](docs/pictures/installed.jpg)

If your homebrew launcher can create forwarders, it can also put Recca NX on the HOME Menu:

<img src="docs/pictures/forwarder.jpg" width="640" alt="Creating a forwarder for Recca NX">

The kit writes a complete `/switch/ReccaNX/` folder:

| In the folder | What it is |
|---|---|
| `recca.nro` | the program, with the game's code from your ROM |
| `Recca.nes` | a copy of your ROM, for levels, graphics and music |
| `README.md` | controls, menu and hidden features ([read it here](docs/PLAYER.md)) |
| `palettes/` | color palettes, and links to more |
| `music/`, `background/` | empty, for your own music and pictures |

Please do not share the finished `recca.nro`: it has the game in it. Share the kit.

The kit checks your ROM first. The contents after the 16-byte header must have the SHA-256
`86174a611f526c54e1b08fc102d0867e9f8d3edb564dfad845a12414216459ea`.

## What it can do

![The menu, with the game modes](docs/pictures/menu-game-mode.jpg)

- No slowdown in busy scenes, or the original speed if you prefer it
- No sprite flicker, filters, TATE mode, palettes, your own background pictures
- Stage select, practice of any part of a stage and all 12 bosses with the
  weapons you choose, hit boxes, infinite lives, unused enemies
- Random games by a code that you can share, with other enemies, stages, bosses and music
- Boss rush against the clock, retry, rewind, 8 saved states, and replays
- Assists: autofire, slower shots, a small hit box
- High scores that stay
- An overlay with score, lives, energy, the boss's hit points and more, on the game or beside it
- Your own music in the game (NSF, IT, XM, S3M, MOD, MP3, OGG, FLAC), from files, folders or
  favorites, and a jukebox
- Rumble
- 720p in handheld mode and 1080p in the dock

[docs/PLAYER.md](docs/PLAYER.md) explains all of it.

## Pictures

Most pictures are from a Switch, some from the PC build of the same program.

### New in this version

<table>
<tr>
<td width="50%"><img src="docs/pictures/random-game.jpg" alt="Random game"><br>Random game: what is mixed, and the code to share</td>
<td width="50%"><img src="docs/pictures/random-colors.jpg" alt="A random game"><br>The same stage never looks the same: other enemies, other colors</td>
</tr>
<tr>
<td width="50%"><img src="docs/pictures/assists.jpg" alt="Assists"><br>Assists, with best scores of their own</td>
<td width="50%"><img src="docs/pictures/menu-buttons.jpg" alt="The buttons"><br>Rewind, retry and the music on the buttons you like</td>
</tr>
<tr>
<td width="50%"><img src="docs/pictures/frame-styles.jpg" alt="Frame styles"><br>Ten frame styles, with a second color and a preview</td>
<td width="50%"><img src="docs/pictures/overlay-gold.jpg" alt="The overlay with a double frame"><br>The same frames in the game</td>
</tr>
<tr>
<td width="50%"><img src="docs/pictures/message-tune.jpg" alt="A message"><br>Messages, here the name of the next tune, stay where you put them</td>
<td width="50%"><img src="docs/pictures/boss-gunship.jpg" alt="The Gunship"><br>A boss with its hit points at the top</td>
</tr>
</table>

### Practice

<table>
<tr>
<td width="50%"><img src="docs/pictures/practice-part.jpg" alt="Stage select"><br>Any part of a stage, with a picture of it</td>
<td width="50%"><img src="docs/pictures/practice-boss.jpg" alt="Boss practice"><br>Any boss, with the weapons you want</td>
</tr>
<tr>
<td width="50%"><img src="docs/pictures/hit-boxes.jpg" alt="Hit boxes"><br>Hit boxes: you in green, enemies in red, bullets in yellow, your shots in blue</td>
<td width="50%"><img src="docs/pictures/boss-health.jpg" alt="The hit points of a boss"><br>How much of the boss is left. This is the one that 1.0 did not have</td>
</tr>
</table>

### Music

<table>
<tr>
<td width="50%"><img src="docs/pictures/change-music.jpg" alt="Change music"><br>Music for each track of the game, and for all others</td>
<td width="50%"><img src="docs/pictures/choose-music.jpg" alt="Choose music"><br>A file, a whole folder or any favorite</td>
</tr>
<tr>
<td width="50%"><img src="docs/pictures/next-music.jpg" alt="The name of the next tune"><br>ZL and ZR change the music while you play</td>
<td width="50%"><img src="docs/pictures/jukebox.jpg" alt="The jukebox"><br>The jukebox, with ZL and ZR for whole pages</td>
</tr>
</table>

### Overlay and picture

<table>
<tr>
<td width="50%"><img src="docs/pictures/overlay-beside.jpg" alt="The overlay beside the game"><br>The game at the left, the overlay beside it</td>
<td width="50%"><img src="docs/pictures/menu-overlay-text.jpg" alt="Fonts, colors and shapes"><br>Fonts, colors, shapes and frames</td>
</tr>
<tr>
<td width="50%"><img src="docs/pictures/overlay-move.jpg" alt="Moving a part of the overlay"><br>Moving the box for messages. The stripes are not part of the game</td>
<td width="50%"><img src="docs/pictures/menu-overlay.jpg" alt="The parts of the overlay"><br>The parts and their places</td>
</tr>
<tr>
<td width="50%"><img src="docs/pictures/menu-filters.jpg" alt="Filters"><br>Filters</td>
<td width="50%"><img src="docs/pictures/menu-palettes.jpg" alt="Palettes"><br>Palettes, with a sample of each stage</td>
</tr>
<tr>
<td width="50%"><img src="docs/pictures/palette-c64.jpg" alt="A Commodore 64 palette"><br>Your own <code>.pal</code> files, here with the colors of a Commodore 64</td>
<td width="50%"><img src="docs/pictures/palette-game-boy.jpg" alt="A Game Boy palette"><br>And with those of a Game Boy</td>
</tr>
</table>

### Stages

<table>
<tr>
<td width="50%"><img src="docs/pictures/stage-green.jpg" alt="Stage 3"><br>Stage 3, with the score, best score and time in one box</td>
<td width="50%"><img src="docs/pictures/stage-purple.jpg" alt="Stage 2"><br>Stage 2, with the overlay in place of the status line</td>
</tr>
<tr>
<td width="50%"><img src="docs/pictures/stage-space.jpg" alt="Area 1"><br>Area 1 of the second quest, with the status line cut off</td>
<td width="50%"><img src="docs/pictures/stage-ring.jpg" alt="Area 4"><br>Area 4, with the overlay in the corners</td>
</tr>
<tr>
<td width="50%"><img src="docs/pictures/stage-violet.jpg" alt="Area 5"><br>Area 5, with lasers from every side</td>
<td width="50%"><img src="docs/pictures/stage-last.jpg" alt="Area 7"><br>Area 7, with the overlay beside the game</td>
</tr>
</table>

### Bosses

BOSS PRACTICE starts at any of them. The overlay shows the name and the hit points.

<table>
<tr>
<td width="50%"><img src="docs/pictures/boss-arms.jpg" alt="Arms"><br>Arms</td>
<td width="50%"><img src="docs/pictures/boss-laser-whip.jpg" alt="Laser Whip"><br>Laser Whip</td>
</tr>
<tr>
<td width="50%"><img src="docs/pictures/boss-turrets.jpg" alt="Turrets"><br>Turrets</td>
<td width="50%"><img src="docs/pictures/boss-warper.jpg" alt="Warper"><br>Warper</td>
</tr>
<tr>
<td width="50%"><img src="docs/pictures/boss-beams.jpg" alt="Beams"><br>Beams</td>
<td width="50%"><img src="docs/pictures/boss-tentacles.jpg" alt="Tentacles"><br>Tentacles</td>
</tr>
<tr>
<td width="50%"><img src="docs/pictures/boss-cannon.jpg" alt="Cannon"><br>Cannon</td>
<td width="50%"><img src="docs/pictures/boss-hatch.jpg" alt="Hatch"><br>Hatch</td>
</tr>
</table>

### On the Switch

<table>
<tr>
<td width="50%"><img src="docs/pictures/gameplay-2.jpg" alt="The overlay in the corners"><br>The overlay in the corners</td>
<td width="50%"><img src="docs/pictures/gameplay-3.jpg" alt="Your own music, with its name at the top right"><br>Your own music, with its name at the top right</td>
</tr>
<tr>
<td width="50%"><img src="docs/pictures/gameplay-4.jpg" alt="A power-up on its way down"><br>A power-up on its way down</td>
<td width="50%"><img src="docs/pictures/gameplay-status-line-1.jpg" alt="The overlay in place of the status line"><br>The overlay in place of the status line</td>
</tr>
<tr>
<td width="50%"><img src="docs/pictures/gameplay-status-line-2.jpg" alt="The pressed buttons light up at the bottom right"><br>The pressed buttons light up at the bottom right</td>
<td width="50%"><img src="docs/pictures/gameplay-status-line-3.jpg" alt="The same line in a later scene"><br>The same line in a later scene</td>
</tr>
<tr>
<td width="50%"><img src="docs/pictures/gameplay-5.jpg" alt="The overlay below the game"><br>The overlay below the game and a background picture around it</td>
<td width="50%"><img src="docs/pictures/gameplay-6.jpg" alt="A busy scene"><br>An extra ship on its way down</td>
</tr>
</table>

### More of the menu

<table>
<tr>
<td width="50%"><img src="docs/pictures/menu-video.jpg" alt="Video"><br>Video</td>
<td width="50%"><img src="docs/pictures/menu-options.jpg" alt="Options"><br>Options</td>
</tr>
<tr>
<td width="50%"><img src="docs/pictures/menu-controls.jpg" alt="Controls"><br>Controls</td>
<td width="50%"><img src="docs/pictures/menu-overlay-music.jpg" alt="The place and size of one part"><br>The place and size of one part of the overlay</td>
</tr>
<tr>
<td width="50%"><img src="docs/pictures/menu-look-neon.jpg" alt="Menu look, neon"><br>Menu look: NEON</td>
<td width="50%"><img src="docs/pictures/menu-look-mono.jpg" alt="Menu look, mono"><br>Menu look: MONO</td>
</tr>
<tr>
<td width="50%"><img src="docs/pictures/menu-experimental.jpg" alt="Experimental sound"><br>Experimental sound</td>
<td width="50%"><img src="docs/pictures/gameplay-7.jpg" alt="An explosion"><br>Your own background picture beside the game</td>
</tr>
</table>

### Hidden in the game

<table>
<tr>
<td width="50%"><img src="docs/pictures/logo-screen-1.jpg" alt="The unused logo screen"><br>The unused logo screen</td>
<td width="50%"><img src="docs/pictures/logo-screen-2.jpg" alt="Its second logo"><br>Its second logo</td>
</tr>
</table>

<img src="docs/pictures/menu-unused-enemies.jpg" width="50%" alt="Two enemies that no stage uses"><br>Two enemies that no stage uses

## How the build works

```text
the disassembly ──> addresses.txt ──┐
                                    ▼
your ROM ─────────────────────> C++ code ──> ARM code ──┐
                                                        ├──> recca.nro
this repository, already compiled for the Switch ───────┘
```

1. **Check.** The kit compares your ROM with the one that its list of addresses is for.
2. **Translate.** `kit/generator.cpp` reads the 6502 program in your ROM and writes C++ that
   does the same, instruction by instruction: 13,905 of them. `kit/addresses.txt` tells it
   where code begins and ends and where jumps lead.
3. **Compile.** The bundled compiler, [Zig](https://ziglang.org) with Clang inside, turns the
   C++ into code for the Switch.
4. **Put together.** `kit/main.cpp` puts that code into a reserved area of `recca_base.nro`.
   That is the rest of the program, compiled from `port/`: hardware model, menu, sound and
   picture. It also writes the folder for the SD card.

The same ROM gives the same `recca.nro`, byte for byte, with the Linux kits for Intel and ARM.

### The disassembly behind it

For version 1.1 the whole game was disassembled into readable source code with names for its
routines, enemies, bosses, music and memory. Built again with your ROM, that source gives the
original byte for byte. It has a repository of its own:
**[Summer-Carnival-92-Recca-Disassembly](https://github.com/sodasoba1/Summer-Carnival-92-Recca-Disassembly)**.
You do not need it for the kit. What the port uses are facts from it:

| File | What comes from the disassembly |
|---|---|
| `kit/addresses.txt` | where the code is, where each indirect jump can lead, where the bosses and the parts of the stages start |
| `port/runtime/game_addresses.hpp` | what is where in the game's memory, for the overlay, practice and hit boxes |
| `port/runtime/game_names.cpp` | names of routines, stages and enemies, for menus, `recca.log` and crash reports |

None of them has code, graphics or music of the game. [A tool of the disassembly](https://github.com/sodasoba1/Summer-Carnival-92-Recca-Disassembly/blob/main/docs/MODDING.md) writes all
three, so a game that was changed there gets its own list of addresses. The kit takes it if it
is next to the ROM and has the same name: `my-recca.nes` and `my-recca.addresses.txt`.

## How the game runs

The NRO is a **static recompilation**, not an emulator in the usual sense. An
emulator reads the game's 6502 instructions while you play and imitates them one by
one. Here they were translated to C++ in advance and compiled to ARM code, so the
Switch runs the game's logic directly.

The game still expects Famicom hardware, so C++ code stands in for it: the picture
chip (PPU), the sound chip (APU), the cartridge's memory switching (MMC3) and the
timing between them. This part does the same job as in an emulator.

```text
your ROM ──> level data, graphics, music data
                        │
buttons ──> game code (recompiled) ──> hardware model ──> picture and sound
```

In every frame:

1. When the screen starts to show the last picture, core 0 reads the buttons and runs the
   game for one Famicom frame. The game writes to the hardware model exactly as it would to
   the real chips.
2. Core 1 draws the 256x240 picture from those writes. Core 2 makes the sound and hands
   it to the console, before anything else on that core.
3. As soon as the picture is ready, core 0 scales it to the screen. Then it waits for the
   sound and for the screen.

**Slowdown.** On a Famicom a busy scene needs more time than one frame has, and then the
game stands still for a frame. With stage 1 full of enemies that is about every third
frame. The hardware model counts the same time, so the game can tell when it is late.
With OPTIONS, NO SLOWDOWN (on from the start) it stops the clock at the end of such a
frame until the game's code is done, so every frame shows a new step. Off is the
original speed. Busy scenes are harder with it, because the original slowed down there.

The ROM is still needed because the C++ code holds only instructions. Enemy patterns,
levels, tiles, palettes, text and music are data, and the game reads them from
`prg.bin` and `chr.bin` while it runs.

### On another platform

Everything except `port/switch/` is standard C++17. The recompiled game, `Machine`,
the renderer and the APU need no library at all. `port/platform/` needs SDL2, and
`platform/desktop_main.cpp` already builds the same program for a PC.

- **A platform with SDL2:** write a small `main()` that fills in `AppOptions` (ROM
  path, data folder, fullscreen) and calls `run_application()`. `port/switch/main.cpp`
  is an example.
- **A platform without SDL2:** use the core directly. One frame looks like this:

```cpp
machine.controller_state = buttons;          // one bit per button
const auto frame = machine.frame;
while (machine.frame == frame) {
    recca::run_block(machine);               // game code
}
// on_video_frame has received the frame; pass it to render_frame()
auto samples = machine.apu.take_samples();   // 48 kHz mono
```

Load the ROM with `load_rom()`, copy its `prg` and `chr` into the machine, set
`record_video` and `audio_enabled`, and call `power_on()` before the first frame.
`port/headless/main.cpp` is a complete program without SDL2.

## Build the kit yourself

You need devkitPro with devkitA64, libnx, switch-sdl2, switch-libvorbis, switch-flac and
switch-libmodplug for the Switch part, and Zig 0.15.2 for the program. No ROM is needed.

```sh
export DEVKITPRO=/opt/devkitpro
export PATH=$DEVKITPRO/tools/bin:$DEVKITPRO/devkitA64/bin:$DEVKITPRO/portlibs/switch/bin:$PATH
make -C port/switch

zig c++ -target x86_64-windows-gnu -std=c++17 -O2 -s -municode -Iport -Ikit \
    kit/main.cpp kit/generator.cpp port/platform/sha256.cpp -o "Make ReccaNX.exe"

python3 tools/package_kit.py --out dist/ReccaNX-kit --program "Make ReccaNX.exe" \
    --zig path/to/zig-x86_64-windows-0.15.2
```

For another system take its Zig release, and leave out `-municode` and `.exe`:

| Kit | `-target` | Zig release |
|---|---|---|
| Linux, Intel/AMD | `x86_64-linux-musl` | `zig-x86_64-linux-0.15.2` |
| Linux, ARM | `aarch64-linux-musl` | `zig-aarch64-linux-0.15.2` |
| macOS, Apple chip | `aarch64-macos` | `zig-aarch64-macos-0.15.2` |
| macOS, Intel | `x86_64-macos` | `zig-x86_64-macos-0.15.2` |

Pack these as `.tar.gz`, because a ZIP made on Windows loses the permission to run them.

To work on the port on a PC, let the kit write the C++ files and build with CMake:

```sh
"dist/ReccaNX-kit/Make ReccaNX.exe" --no-wait --source build/game Recca.nes
cmake -S port -B build/pc -DRECCA_GAME_DIR=$PWD/build/game -DRECCA_TEST_ROM=$PWD/Recca.nes
cmake --build build/pc && ctest --test-dir build/pc
```

| Folder | Contents |
|---|---|
| `kit/` | the program that makes the NRO |
| `port/runtime/` | memory, MMC3, timing, interrupts |
| `port/video/`, `port/audio/` | picture and sound chip, HD tiles, NSF and other music |
| `port/platform/` | window, menu, input, files, start modes |
| `port/switch/` | start-up on the Switch and the Switch build |

## Why the manual is empty

OPTIONS, MANUAL opens a small book, but its pages are placeholders for now. The game's original
manual has artwork and text that belong to its publisher, so it is not in this repository or in
the kits, just like the ROM. Version 1.3 is planned to have a new manual, written and drawn for
Recca NX.

## License

Copyright (C) 2026 sodasoba1

The code of Recca NX is free software under the [GNU General Public License, version 3](LICENSE).
You may use, change and share it. If you share a changed version, keep the copyright notice
and publish its source code under the same license. It comes without any warranty.

The libraries, the fonts and the bundled compiler keep their own licenses, which are in
[licenses/](licenses). The license does not cover the game itself.

This is a fan project. It is not connected to Naxat Soft, Nintendo or any owner of the game.
