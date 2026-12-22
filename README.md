# Recca NX

Play *Recca* (Summer Carnival '92, Famicom, Naxat Soft) as a native Nintendo Switch
program, made on your own PC from your own ROM.

There is no ROM and no game code in this repository. The kit reads the game from your ROM
and builds `recca.nro` for you.

![The game running on a Switch, with the overlay](docs/pictures/gameplay-1.jpg)

All pictures of the game on this page were taken on a Switch.

- [Make your copy](#make-your-copy)
- [What it can do](#what-it-can-do)
- [Pictures](#pictures)
- [How the kit works](#how-the-kit-works)
- [How the game runs](#how-the-game-runs)
- [Build the kit yourself](#build-the-kit-yourself)
- [License](#license)

## Make your copy

You need:

- a Switch that runs homebrew,
- a PC with Windows 10 or 11, 64 bit,
- your own clean dump of the Japanese Famicom game as a `.nes` file of 262,160 bytes.

Nothing has to be installed. The download has its own compiler.

1. Download `ReccaNX-kit.zip` from the [releases page](../../releases) and unpack all of it.
   If there is no release yet, you can [build the kit yourself](#build-the-kit-yourself).
2. Drag your `.nes` file onto `Make ReccaNX.exe` and wait for "Done", about a minute.
3. Copy the folder `switch` from `Copy to SD card` to the top of your SD card.
4. Start **Recca NX** from the Homebrew Menu.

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
- Stage select, boss practice with all 11 bosses, infinite lives, unused enemies
- High scores that stay, and a save state
- An overlay with score, lives, energy and more that you can arrange
- Your own NSF and MP3 music in the game, and a jukebox
- 720p in handheld mode and 1080p in the dock

[docs/PLAYER.md](docs/PLAYER.md) explains all of it.

## Pictures

### The game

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
</table>

### The menu

<table>
<tr>
<td width="50%"><img src="docs/pictures/menu-filters.jpg" alt="Filters"><br>Filters</td>
<td width="50%"><img src="docs/pictures/menu-palettes.jpg" alt="Palettes, with a sample of each stage"><br>Palettes, with a sample of each stage</td>
</tr>
<tr>
<td width="50%"><img src="docs/pictures/menu-overlay-text.jpg" alt="The letters of the overlay"><br>The letters of the overlay</td>
<td width="50%"><img src="docs/pictures/menu-overlay-music.jpg" alt="The place and size of each part"><br>The place and size of each part</td>
</tr>
<tr>
<td width="50%"><img src="docs/pictures/overlay-move.jpg" alt="Moving a part of the overlay"><br>Moving a part of the overlay</td>
<td width="50%"><img src="docs/pictures/overlay-move-music.jpg" alt="The same during the game"><br>The same during the game</td>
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

## How the kit works

```text
your ROM ──> C++ code ──> ARM code ──┐
                                     ├──> recca.nro
this repository, already compiled ───┘
```

1. `kit/generator.cpp` reads the 6502 program in your ROM and writes C++ that does the same,
   instruction by instruction. It needs `kit/addresses.txt`, a list of the addresses where
   code begins and ends and where jumps lead. The list holds addresses only.
2. The bundled compiler, [Zig](https://ziglang.org) with Clang inside, turns that into code
   for the Switch.
3. `kit/main.cpp` puts the code into a reserved area of `recca_base.nro`. That is the rest of
   the program, compiled from `port/`: hardware model, menu, sound and picture.

It works offline, and the same ROM always gives the same `recca.nro`.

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

You need devkitPro with devkitA64, libnx and switch-sdl2 for the Switch part, and Zig
0.15.2 for the program. No ROM is needed.

```sh
export DEVKITPRO=/opt/devkitpro
export PATH=$DEVKITPRO/tools/bin:$DEVKITPRO/devkitA64/bin:$DEVKITPRO/portlibs/switch/bin:$PATH
make -C port/switch

zig c++ -target x86_64-windows-gnu -std=c++17 -O2 -s -municode -Iport -Ikit \
    kit/main.cpp kit/generator.cpp port/platform/sha256.cpp -o "Make ReccaNX.exe"

python3 tools/package_kit.py --out dist/ReccaNX-kit --program "Make ReccaNX.exe" \
    --zig path/to/zig-x86_64-windows-0.15.2
```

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
| `port/video/`, `port/audio/` | picture and sound chip, HD tiles, NSF and MP3 |
| `port/platform/` | window, menu, input, files, start modes |
| `port/switch/` | start-up on the Switch and the Switch build |

## License

Copyright (C) 2026 sodasoba1

The code of Recca NX is free software under the [GNU General Public License, version 3](LICENSE).
You may use, change and share it. If you share a changed version, keep the copyright notice
and publish its source code under the same license. It comes without any warranty.

The libraries, the fonts and the bundled compiler keep their own licenses, which are in
[licenses/](licenses). The license does not cover the game itself.

This is a fan project. It is not connected to Naxat Soft, Nintendo or any owner of the game.
