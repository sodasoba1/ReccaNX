# Recca NX

This folder has everything you need to play *Recca* (Summer Carnival '92, Famicom, Naxat
Soft) on a Nintendo Switch that runs homebrew. The Recca NX kit made `recca.nro` on your
PC from your own ROM.

**Please do not share `recca.nro` or this folder.** Both have the game in them. Others can
make their own with the kit.

- [Start](#start)
- [Controls](#controls)
- [Menu](#menu)
- [Hidden features](#hidden-features)
- [If something goes wrong](#if-something-goes-wrong)

## Start

1. Copy the folder `switch` from `Copy to SD card` to the top of your SD card. If the card
   has a `switch` folder already, let your PC merge the two. The game is then in
   `/switch/ReccaNX/`.
2. Open the Homebrew Menu and start **Recca NX**.
3. L or R opens the menu.

Everything stays in this one folder:

| File | Purpose |
|---|---|
| `recca.nro` | the program with the game's code |
| `Recca.nes` | your ROM: levels, graphics and music are read from it |
| `recca_data/prg.bin` | game program and level data from your ROM |
| `recca_data/chr.bin` | graphics from your ROM |
| `recca_data/chr_sheet.png` | all tiles as a picture you can edit |
| `music/` | your own music files (`.nsf`, `.mp3`, `.ogg`, `.flac`, `.it`, `.xm` and others); made on the first start |
| `background/` | your own `.png` and `.jpg` pictures; made on the first start |
| `palettes/*.pal` | your own palettes, if you add any |
| `recca.cfg` | menu settings |
| `recca_scores.bin` | high scores, which the original loses at power-off |
| `recca_scores_assisted.bin`, `recca_scores_extra.bin` | those of games with assists, and of random games and the boss rush |
| `saves/` | saved states, `replays/`, and `records.txt` with the times of the boss rush and the scores of random games |
| `recca_favorites.txt` | the favorites in the jukebox |
| `recca.log` | log of the last run: frame rate, late frames and their causes, sound. OPTIONS, WRITE A LOG turns it off |
| `recca_crash.log` | details of a crash, if there was one |

`chr_sheet.png` is grey because the game stores only a number from 0 to 3 for each
pixel and picks the colors while it runs. To change the graphics, keep the size
(512x1024) and the four grey levels. Delete the file to get the original back.

## Controls

| Switch | Game |
|---|---|
| D-pad or left stick | move |
| A or X | A |
| B or Y | B |
| Minus | SELECT |
| Plus | START |
| L or R | open or close the menu |
| ZL, ZR | the last and the next piece of music |
| Right stick, pressed | hold to go back in time |

CONTROLS, BUTTONS sets each button, also ZL, ZR and the stick presses, to A, B, A AND B,
SELECT, START, MENU, MUSIC BACK, NEXT MUSIC, REWIND, RETRY or NOTHING. If you used an older
version, your buttons stay as they were, but pressing the right stick is REWIND now if it did
nothing. RETRY has no button until you choose one. One button always keeps MENU. In the menu itself A selects and B goes back, whatever they do in the game.

**RUMBLE** shakes the controller, SOFT or STRONG: a little for small explosions, more for big
ones and the bomb, and most when you lose a ship. It is off at first, and a change
shakes once to show how it feels. If nothing happens, look at System Settings, Controllers and
Sensors, Controller Vibration on the console. `recca.log` has a line `vibration:` about it.

## Menu

A selects, B goes back, left and right change a value. Settings are saved when the
menu closes.

| Page | What it has |
|---|---|
| Video | scaling, aspect ratio, place and size on the screen, filters, crop, status line, no flicker (no sprite limit), reduce flashing, custom sprites, TATE mode, background picture |
| Audio | main volume, music, sound effects, change music, remove pops, and EXPERIMENTAL with more sound options and the jukebox |
| Game mode | a window for each mode: stage select, boss practice, boss rush, random game, Score Attack, Time Attack, Zanki mode. Each has its settings, a picture and START. The sound test starts at once |
| Palettes | palette, color swaps for the background and the sprites, with a sample picture |
| Overlay | score, lives, energy and more on top of the game |
| Controls | buttons, left stick on or off, turn with TATE mode, rumble |
| Options | original intro, logo screen, open last mode, no slowdown, infinite lives, assists, hit boxes, unused enemies, menu look, write a log |

The main page also has retry, save state, load state, replays, reset and exit. EXIT needs a
second press and returns to the Homebrew Menu.

The pictures are not stored in the NRO. A second copy of the game plays the chosen
stage or boss for a few seconds in the background, and the menu shows the result in
your colors. This takes a moment the first time.

**No flicker:** a Famicom shows at most 8 sprites on a line. Games with more take
turns, so the sprites flicker. This option removes the limit.

**Place on the screen and size:** the game can stand at the left, in the middle or at the
right, which leaves more room for the overlay at the other side. SIZE makes it smaller. With
INTEGER scaling it goes down to the next whole size.

**Reduce flashing** softens sudden changes in the brightness of the whole picture by mixing
it with the ones before. Small flashing things, such as shots, stay as they are.

**Music and sound effects:** the game's sound driver plays both on the same five
channels and notes at `$0300` to `$0304` which one uses each channel. The C++ sound
chip reads that note and gives each group its own volume.

**Remove pops:** the chip's pulse and noise channels only push the speaker one way, so the
start and end of a note move the whole wave and can pop. With this option each note swings
evenly around the middle. Turn it off for the original output.

### Practice

GAME MODE, STAGE SELECT and BOSS PRACTICE let you try one place again and again.

- **PART** starts a stage in the middle. The parts are named after their first enemy or boss.
  To get there, the program plays the stage without you as fast as it can, so a late part can
  take some seconds. The next start of the same part is quick.
- **WEAPON**, **WEAPON LEVEL** and **OPTIONS** choose what the ship has. A new ship gets the
  same again. AS AT THE START and NONE leave the ship as the game does.
- **OPTIONS, SHOW HIT BOXES** draws what the game compares when it looks for hits: green for
  you, red for enemies, grey for things that cannot be hit now, yellow for bullets, blue for your shots and orange for items.
- The overlay's part **BOSS** shows the name of a boss and the hit points it has left.

### Retry, saved states and going back

- **RETRY** starts the boss, the part or the boss rush again at once. In a normal or a random
  game it goes back to the start of the stage that you are in, with the weapons you had there.
- **SAVE STATE** and **LOAD STATE** have 8 places; left and right choose one. They are files, so
  they are still there another day.
- **Going back:** hold the button for REWIND, at first the right stick. It goes back at twice the
  speed, up to 30 seconds. Let go to play on from there.

### Boss rush

All 12 bosses in a row with the weapons that you choose, against the clock. The overlay shows
the boss's number and the time, which stands still during a pause. START at the end tries
again. The best time is kept for each choice of weapons. Infinite lives, assists and going back
make a time that does not count.

### Random game

The game changes the script of the stages in memory; the ROM stays as it is.

- **OTHER ENEMIES:** in each part of a stage, waves get other enemies that come from the same
  side and are about as strong. Ships with weapons stay where they are.
- **OTHER STAGE ORDER:** the two halves of stage 1, stages 2 and 3 and areas 1 to 6 are mixed.
  Four of them and stage 4 make the first quest, the others and area 7 the second. The banners
  keep their names.
- **OTHER BOSSES:** all but the final boss change places.
- **OTHER MUSIC:** the stages' music changes places. If ALL OTHER TRACKS on the MUSIC page picks from
  your own files, the code decides which ones; that is the same only with the same files.
- **OTHER COLORS:** each stage gets its own.

All of that follows from a code of six letters and digits, also what is mixed. The same code is
the same game on every console, so send it to a friend. **WHICH GAME** is A NEW ONE, TODAY'S
GAME, which is the same for everybody and changes at midnight UTC, or THIS CODE. **ENTER A CODE**
opens the keyboard and sets all of the choices as well. The best score for each code is kept.

The menu shows the code of the game that you are playing at the top, with **SAME CODE FROM THE
START** and **TRY A NEW CODE**. RETRY only goes back to the start of the stage. After the last
ship the code is on the screen with your score and the best one: A plays the same code again,
SELECT another one, and START goes to the title screen of the original game. **BACK TO THE NORMAL
GAME** and RESET in the menu do that at any time.

### Replays

The program always remembers the buttons of the game that you are playing. **REPLAYS, SAVE THIS
GAME** writes them to a small file, from the start of the game, or from the last retry or loaded
state. What you took back by rewinding is not in it. While you watch one, hold A or B to go
faster. At its end you play on from there. A replay needs the same ROM, and may not work in a
later version of the program.

### Assists

OPTIONS, ASSISTS:

- **AUTOFIRE:** the ship fires by itself. B works the other way round: hold it to charge the
  bomb, let go to drop it.
- **ENEMY SHOTS** at 75% or 50% of their speed. Beams that belong to an enemy do not change.
- **SMALL HIT BOX:** enemy shots hit only the middle of the ship, 1 pixel around its center
  instead of 3. Touching an enemy is the same as before.

A game with an assist, or one in which you went back in time, has its own best scores, so the
others stay honest. Infinite lives do not change the table of best scores, as before.

### Your own music

AUDIO, CHANGE MUSIC replaces any of the game's 22 pieces of music. Put your files in the
`music` folder and restart: `.nsf` (music from other Famicom games), `.mp3`, `.ogg`, `.flac`, and
tracker music such as `.it`, `.xm`, `.s3m` and `.mod`.

- **GAME TRACK** chooses the piece to replace. The help line says where it plays.
- **PLAY INSTEAD:** A opens your music folder. A on a file takes it, and A on a folder opens
  it. The rows with a star take more than one: ANY FILE IN THIS FOLDER, also from the folders
  inside it, ANY FAVORITE, or the game's own music. Right plays a file first, left stops it,
  and B goes back without a choice. **SONG** chooses one of the songs inside an NSF file. You
  hear each choice at once, because LISTEN HERE is on.
- **USE IT** turns the choice for that game track on and off.
- **ALL OTHER TRACKS** says what plays for tracks without a choice: the original, all your
  files, your favorites, one folder, the game's own tracks, or files and tracks mixed. It
  picks something each time a game track starts. Short pieces such as GAME OVER stay as they are.
- **WHEN A TUNE ENDS** before the game changes its track, THE SAME AGAIN starts it again, and
  ANOTHER ONE goes on: with the next song in the file, then from the same folder or list.
  Chip tunes have no end of their own, so with ANOTHER ONE they fade out after two and a half
  minutes.
- **ZL and ZR** go back and forward while you play, and the name shows for a moment. This works
  with the original music, too: ZR picks a favorite, or any file if there are none, until the
  game starts its next track.

The game does not notice any of this. Its sound driver keeps running, the C++ sound chip
mutes the music's share of the channels, and the file is mixed in. The sound effects
stay. Files are opened and read on a thread of their own, so a slow SD card does not hold up
the game. A file that cannot be played leaves the original music, or the next one plays, and `recca.log` names it.
An NSF file holds 6502 code, so a small 6502 interpreter plays it on a second copy
of the sound chip.

Some Famicom games had an extra sound chip in the cartridge, and NSF files say which one
they need. These play: Konami VRC6, Nintendo MMC5, Namco 163, Sunsoft 5B and the Famicom
Disk System, and the Konami VRC7 with its FM sound. Files for the European console play at its
speed.

### Experimental sound

AUDIO, EXPERIMENTAL changes the sound beyond what the console does. All are off at first. The page
plays the current music while you try them, unless LISTEN HERE is off.

- **STEREO** spreads the chip's five channels, which the original mixes to mono. SOFT moves
  the two pulse channels and the noise a little to the sides. WIDE puts pulse 1 and the
  triangle left, pulse 2 and the noise right. CHIP PINS puts the pulses left and the rest
  right, as the chip has one output pin for each of these groups.
- **SOUND OUTPUT** chooses what the sound passes on its way out. PRO SOUND takes it straight
  from the chip, like the hardware mod of that name. FAMICOM and NES add the filters of
  those consoles. The NES has the least bass and treble.
- **BASS BOOST** raises everything below about 120 Hz. **ROOM** adds a short echo.
- **SMOOTH TRIANGLE** replaces the 32 steps of the bass channel with straight lines.
  **SOFT NOISE** takes the hiss from drums and explosions.
- **CLONE PULSES** swaps two of the pulse tones, as many clones of the console do.

### Jukebox

AUDIO, EXPERIMENTAL, JUKEBOX plays the `music` folder and the game's own tracks.

- **What plays** is next to the logo, and moves along if its name is too long.
- **Names in any language.** Letters that the menu's font does not have, such as Japanese ones,
  come from the fonts of the console or the PC.

- **Large collections.** Folders inside `music` show up as folders. Any list with more than
  200 tracks is divided into A, B, C and so on, so there is no need to sort files by hand.
- **Buttons.** A opens a folder, plays a track or pauses it. B leaves a folder. Right on a
  folder plays all that is in it, and left and right on a track go to the last and the next
  one. ZL and ZR go up and down a page, and X and Y jump to the next and the last letter. Hold
  a button to go faster. Minus marks a favorite.
- **SHOW** limits the list to CHIP TUNES (`.nsf`), MP3, RECCA or FAVORITES. **VIEW** lists by
  folder or everything from A to Z. **ORDER** is as listed, shuffle or repeat one. **FIND**
  opens the keyboard and looks for part of a name in all folders.
- An NSF file is one row. Its songs play one after the other. Chip tunes have no end of
  their own, so they fade out after two and a half minutes unless REPEAT ONE is on.

The button at the right end of the player shows the sound wave on the whole page. A pauses there,
and B goes back to the list.

At the start only the names in the `music` folder are read, on a thread of its own, while the
game already runs. A file is opened when it plays, and `recca.log` says how many files were
found and how long that took. Favorites are in `recca_favorites.txt`, one name in each line.

### Background

VIDEO, BACKGROUND fills the space around the game with a picture from the `background`
folder. Any size up to 4096x4096 works, and 1920x1080 or 1280x720 fits exactly. Other
shapes are enlarged until they fill the screen.

### TATE mode

VIDEO, TATE MODE turns the picture, the menu and the overlay by a quarter turn, for a
screen that stands on its side. TOP TO THE LEFT and TOP TO THE RIGHT say which way the
top of the picture points. Choose FIT SCREEN for SCALING to use the whole width.

If the controller turns together with the screen, as in handheld mode, turn on CONTROLS,
TURN WITH TATE MODE. Up is then up in the picture for the directions and the left stick.

### Menu look

OPTIONS, MENU LOOK changes the colors of the menu and the overlay. THEME has six pairs of
colors, and RECCA is red and yellow. MAIN COLOR and SECOND COLOR make your own pair.
Without MOTION nothing slides or fades.

### Overlay

OVERLAY on the main page shows parts of the game's state in small boxes: the frame rate
with the CPU time per frame, the name of the music, the score, the high score, the lives,
the energy, the ship's speed, the time, a controller that lights up what you press, and the
hit points of a boss. MESSAGES are the boxes that come up for a moment, such as the name of
the next tune or a saved state.

- **PRESET** has ready-made arrangements to start from. YOUR OWN brings back what you made.
- **MOVE ON SCREEN** shows the game with all boxes. The directions choose the next box on that
  side, A picks it up, A puts it down and B undoes. The stick moves it freely, as fast as you push.
  A press of the d-pad is one step, and held it glides. The box lines up with others near it and
  with the grid. From the first move on, every box stays exactly where it is, whatever VIDEO, STATUS LINE and the other parts
  do; only those in the status line follow it. Y and X make the box smaller and
  larger. ZL and ZR change the grid that boxes snap to: off, 8, 16 or 32. Stripes show what is
  not the game, and where its status line is hidden.
- − there joins the box with another one, at first with the nearest, and you see at once how it
  looks. The directions choose any other box, − goes on to the next side (below, right, above,
  left), A keeps it and B goes back. X takes the last part out of the box instead, and you carry it
  on from there.
- The picture on these pages is the whole screen as it is now, small, with a box in its real size
  below it. Y shows the overlay without the menu until the next press.
- **BESIDE THE GAME** keeps all boxes off the picture where the screen has room next to it.
  Move the game to one side with VIDEO, PLACE ON THE SCREEN to get one wide space.
- Left and right on a part choose its place: off, one of six at the top and bottom, or one
  of three in the status line (see below).
- A on a part opens its own page. **ORDER** moves it up or down among the parts at the
  same place, **JOIN** puts it in one box with the part before it, beside or below, and **SIZE** makes
  this box bigger or smaller than the others. For MUSIC, **WIDTH** is how much of a name is
  seen; a longer one moves through the box. **MOVE BACK** lines it up
  with the others again, and so does another place.
- MESSAGES have **COMES IN** and **GOES OUT**: at once, fade, slide from the nearest edge, pop,
  bounce, unroll, flip, type or glitch. The menu shows it while you choose. OFF hides all
  messages, also the one on the last screen that asks for START.
- **TEXT AND BOXES** has eleven fonts, five sizes, an outline for the letters, and colors for
  the text, the names, the boxes and their frames. Boxes are solid, opaque, clear or not there,
  shaped like a pill, rounded, square or with cut corners, and their frame can be thin or thick.
  **FRAME STYLE** has ten kinds: fade, two colors across or down, solid, double, dashes, corners,
  neon, flowing colors and a moving light.
  Without **NAMES** only the values show.

Boxes at the same place are stacked, around those that you moved. If they need more room than the screen has, the text
gets smaller and then joined parts are split again, so they never cover each other. Boxes
that you moved keep their size and place, so they can.

| Part | Address |
|---|---|
| Score | seven digits at `$78` to `$7E`, lowest first |
| Time | six digits at `$7F` to `$84`: minutes, seconds, hundredths |
| Lives | `$86` |
| Speed | the counter at `$8D` that SELECT moves |
| Energy | the upper half of `$8E`, 0 to 8 |
| Boss | hit points of the first enemy at `$05D1` |
| High score | `$07F4` or `$F0`, by mode; in Time Attack the best time at `$F7` |

The high score turns into your score once that is better. The names of the music are from
the game's soundtrack.

The overlay reads these addresses in the game's memory. It never reads the picture back.

### The status line

The game draws its status line in the lowest 32 of the 240 lines, below a split at line
208. The title, the menus of the game and the ending have no such split and stay whole.
VIDEO, STATUS LINE has three choices for the time you play:

- **SHOWN** is the original.
- **COVERED** hides it behind plain black. Parts of the overlay with the
  places STATUS LINE LEFT, MIDDLE and RIGHT sit there. While it is
  not covered they go to the bottom of the screen. The overlay's preset STATUS LINE, or a part
  that you put there, covers it. When no part is left there, your choice before that
  comes back.
- **CUT OFF** leaves it out and gives the space to the rest of the picture. Use the overlay
  to see the score, lives and energy.

The program draws 1280x720 pixels in handheld mode and 1920x1080 in the dock, and changes
when you dock the console during play:

| | Handheld, 720 lines | Docked, 1080 lines |
|---|---|---|
| Whole picture, INTEGER | 3 times, 720 | 4 times, 960 |
| Whole picture, FIT SCREEN | 3 times, 720 | 4.5 times, 1080 |
| Without the status line, INTEGER | 3 times, 624 | 5 times, 1040 |
| Without the status line, FIT SCREEN | 3.46 times, 720 | 5.19 times, 1080 |

### Filters

VIDEO, FILTERS changes how the pixels look on the screen. The game stays visible beside
the settings.

- **LOOK** sets the next four together: CLEAN, SCANLINES, ARCADE, OLD TV or HANDHELD.
- **SCANLINES** is the darkness between the lines.
- **DOTS** are the color STRIPES of an arcade tube, the SLOTS of a TV, or the pixel GRID
  of a handheld.
- **GLOW** puts light around bright parts, and **CURVED** bends the picture like a tube.
- **PIXELS** is how they are enlarged. NEAREST suits INTEGER with square pixels. For
  every other combination SHARP keeps all pixels the same size.
- **SMOOTHED TILES** draws the graphics with 2 to 4 times the detail and rounds the stairs
  in slanted edges. It is off by default.

On a Famicom the pixels are a little wider than high. ASPECT, NES 8:7 gives them that
shape, and TV 4:3 is a bit wider still.

These are not shader programs. The scanlines and dots are one picture, calculated for the
exact number of pixels that the game covers, and calculated again when you dock the
console. Every pixel of it gets the average over its own area. That keeps the lines even
when a game line is 4.5 pixels high, where a fixed pattern would show thick and thin
bands. The light that the pattern takes away is mostly given back, except in parts that
are already white.

SMOOTHED TILES uses the Scale2x and Scale3x rules. The background and the sprites are
enlarged separately, so a ship keeps its shape whatever is behind it.

### Palettes

The game picks colors by number, from 0 to 63. A palette says what each number looks
like on the screen, so changing it recolors the whole game.

- **PALETTE** has 12 built-in choices, among them the PlayChoice-10 arcade colors. To add more, make a folder named `palettes`
  next to the NRO and put `.pal` files in it. The usual emulator format works: 192
  bytes, a red, green and blue byte for each color. The files appear after the
  12 built-in palettes, under their file names.
  `palettes/README.md` in the source code lists where to get some.
- **BACKGROUND** and **SPRITES** swap colors: they move every color 1 to 11 steps
  around the Famicom's 12 hues. Greys and brightness stay the same.
- **SAMPLE** chooses the picture: the game you paused, any stage or any boss.

## Hidden features

The original game contains modes and codes that it never mentions. The button codes still work, and the menu reaches the same
features without them.

| Feature | Original code | In the menu |
|---|---|---|
| Infinite lives | Hold SELECT during the intro to open CHANGE LIMIT, then hold A+B+SELECT+START+Up | OPTIONS, or any window under GAME MODE |
| Zanki mode, 50 lives | Press START on the title, then hold A+B+SELECT+START+Up while it fades | GAME MODE, ZANKI MODE |
| Sound test | Press START on the title, then hold SELECT while it fades | GAME MODE, SOUND TEST |
| Stage select | In the sound test hold A+B+START and tap SELECT once per stage | GAME MODE, STAGE SELECT |
| Time Attack score goal | Hold SELECT during the intro to open CHANGE LIMIT | GAME MODE, TIME ATTACK |
| Boss practice | none | GAME MODE, BOSS PRACTICE |
| Unused logo screen | none, nothing in the game opens it | OPTIONS, LOGO SCREEN - ALTERNATIVE INTRO |
| Unused enemies | none, no stage uses them | OPTIONS, UNUSED ENEMIES |

What happens inside the game:

- **Infinite lives:** the game writes `$F8` to address `$07FD`. When the ship is
  destroyed, the code at `$FA48` finds that value and skips the step that takes a
  life. The menu setting keeps the value there, so it works in every mode and can
  be changed in the middle of a game.
- **Zanki mode and sound test:** after the title fades, the code at `$D444` looks
  at the buttons being held and picks the mode. The menu holds them for you.
- **Stage select:** each tap moves the number at `$01B5` to the next stage. The menu
  writes the stage you chose to the same address. Stages 1 to 4 are the normal game,
  areas 1 to 7 are the second quest, and the last entry is the ending.
- **The second quest:** after the staff roll the game shows TO BE CONTINUED, writes the number of
  area 1 to `$01B5` and waits for the console's RESET button, which leaves the memory as it is.
  Press START on that screen: the program does the same reset and goes to the title screen.
- **Score goal:** Time Attack checks the score at two minutes and ends the run if it
  is below the goal, normally 10000. The goal is a digit at `$07FC` and its place at
  `$07FB`. The menu writes both and saves your choice. The original's CHANGE LIMIT
  screen changes the same two values until a reset.
- **Boss practice:** each stage is a list of commands that place enemies, change the
  background and start the boss. The address of the next command is in `$6F` and
  `$70`. The menu starts the stage and moves that address to the command that starts
  the boss. All 12 bosses can be chosen, and the game continues normally after the fight.
- **Parts of a stage:** the program puts a waiting command into its copy of the list, lets the
  stage run until the game gets there, and puts the original command back.
- **Unused logo screen:** 286 bytes at `$D4C7` draw two joke logos with
  explosions. The game never calls them. With the checkbox on they run at the end of
  the intro, or first if the intro is off, and the title follows.
- **Unused enemies:** enemies `00` and `3E` work but appear in no stage. `00` flies in
  curves and leaves a trail of shots, and `3E` drifts straight down. The menu shows both in
  the running game. Each has a checkbox: `00` takes the place of the first formation of stage 1, and `3E` of the
  second. The change applies the next time a game starts, and only in memory. Your
  ROM files stay as they are.
- **Score Attack and Time Attack** are on the title screen. The menu sets the title
  cursor, `$2F`, and presses START.

**OPTIONS, MANUAL** has placeholder pages for now. The original manual belongs to the game's
publisher, so it is left out. A new one is planned for version 1.3.

The OPTIONS checkboxes stay as you set them, every time you start the program:

- **ORIGINAL INTRO** off goes straight to the title screen.
- **OPEN LAST MODE** skips the title too and starts the mode, stage or boss that you
  last started from GAME MODE.

## If something goes wrong

- **The game asks for a ROM:** `Recca.nes` is not in the same folder as `recca.nro`, or it
  is another version. Run the kit again and copy its folder again.
- **It closes at once or stutters:** look at `recca.log` and `recca_crash.log` in this
  folder. They say where in the game it was: the routine, the stage script and the enemies. They have no personal data, so you can attach them to a report.
- **A new version of the kit:** run it and copy the `switch` folder over the old one. Your
  settings, scores, music and palettes stay.

Recca NX is Copyright (C) 2026 sodasoba1 and free software under the GNU General Public
License, version 3. The source code is at https://github.com/sodasoba1/ReccaNX. This license
and those of the libraries and fonts are in the folder `licenses`. They do not cover the game.
