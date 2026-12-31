# Changes

## 1.2

### New

- **Random game:** other enemies, stages, bosses, music and colors, made from a code of six
  letters and digits. Send the code to a friend for the same game, or play today's.
  The code is in the menu and on the game over screen, with a button for the same one and one
  for a new one.
- **Boss rush:** all 12 bosses in a row against the clock, with the best time for each ship.
- **Retry:** back to the start of the stage, part or boss at once, also with a button.
- **Rewind:** hold the right stick down to go back up to 30 seconds. If you used an older version,
  it gets this use too, unless you gave it another one.
- **Replays:** save the game that you just played, watch it, and play on from its end.
- **Assists:** autofire, slower enemy shots and a small hit box, with their own best scores.
- 8 saved states that are still there another day, instead of one until you exit.
- **Messages** can be moved, resized and turned off like the other boxes, and come and go with
  one of eight animations.
- **Ten frame styles** for the boxes, with a second color.
- A long music name moves through its box, which can be 10, 18 or 28 letters wide.
- **Music in more formats:** IT, XM, S3M, MOD and other tracker music, OGG and FLAC.
- **NSF files for the Konami VRC7** play with all their channels.
- **The jukebox** shows what plays next to the logo, and its sound wave on the whole page.
- The code of a random game also decides the colors of each stage and which of your own music
  files play. ENTER A CODE takes one from a friend.

### Not in this version

- OPTIONS, MANUAL has placeholder pages. The original manual belongs to the game's publisher, so
  it is left out. A new one, made for Recca NX, is planned for 1.3.

### Changed

- Joining boxes: choose the other box and the side, and see the result before you keep it.
- A covered status line is plain black, without the colored bar.
- While you move boxes, stripes show what is not the game and where the status line is hidden.
  The stick moves a box freely, and boxes line up with those near them.
- The pages about the overlay show the whole screen as it really is, with a box in its real size
  below. Y shows the overlay without the menu.
- Bosses are in the order in which the game shows them, in the boss practice and the boss rush.

### Fixed

- A part that leaves its box keeps the size of its text, also when that makes room.
- Boxes keep their size when a boss comes, and are as large in the game as in the menu.
- REAL SIZE on the overlay's pages is the size that the box has on the screen.
- Names of files and folders with Japanese, Korean, Chinese or Cyrillic letters show in full.
- Messages that stay for a while, such as the one for START on the last screen, could hardly be
  seen with MOTION on.
- NSF files take up to eight times less work, depending on the notes. Heavy ones could stutter.
- NSF files that play samples by themselves were cut off and started again in every frame.
- NSF files for the European console were too fast and too high.
- After a random game, START on the title screen began it again, with its colors and music. Now
  the original game is back. BACK TO THE NORMAL GAME and RESET in the menu do the same.
- Boxes no longer jump or change their size when another one is moved, resized or taken out of a
  shared box.
- The last screen after the staff roll, TO BE CONTINUED, waits for the console's RESET button.
  START does it now: the title screen comes back, NORMAL GAME starts with area 1, and the best
  scores stay. RESET in the menu does the same on that screen. It went back to stage 1 before.

## 1.1

The game was [disassembled completely](https://github.com/sodasoba1/Summer-Carnival-92-Recca-Disassembly)
for this version. The kit's list of addresses, the names and the places in memory that the
port uses now come from that source. See
[The disassembly behind it](README.md#the-disassembly-behind-it).

### Practice

- STAGE SELECT starts at any of 104 parts, named after their first enemy or boss.
- BOSS PRACTICE has all 12 bosses under their names. The Rammer of stage 4 was missing.
- Weapon, weapon level and options can be chosen for both, and a new ship keeps them.
- OPTIONS, SHOW HIT BOXES.
- The overlay's part BOSS shows the name and the hit points of a boss.

### Music

- PLAY INSTEAD opens the music folder to choose a file, a folder with all folders inside it,
  any favorite or the original. A choice is in use at once.
- ALL OTHER TRACKS can play your favorites or one folder.
- WHEN A TUNE ENDS: the same again, or another one.
- ZL and ZR change the music during the game, and go page by page through long lists. In a
  settings file from 1.0 they get this use if they did nothing before.
- The name of a new tune shows for a moment.

### Overlay and picture

- Six more fonts, colors for text, names, boxes and frames, four shapes, frames of any
  thickness, an outline for the letters, and opaque boxes.
- BESIDE THE GAME keeps the overlay off the picture where there is room.
- MOVE ON SCREEN: boxes glide while a direction or the stick is held, also diagonally, and snap
  to a grid of 8, 16 or 32 units. The directions choose the next box on that side.
- A box that was moved stays where it is. Before, it shifted with the status line's setting, the
  preset and the boxes around it.
- VIDEO, PLACE ON THE SCREEN and SIZE.

### Kit

- Kits for Linux (Intel/AMD, ARM) and macOS (Apple chip, Intel). The ones for macOS are not
  tested on a Mac yet.
- Makes a changed game, too, if its list of addresses is next to the ROM.

### Other

- CONTROLS, RUMBLE.
- `recca.log` and `recca_crash.log` say in which routine and stage script the game was and which
  enemies were there.

### Fixed

- A replacement tune that ended left silence until the game changed its track.
- With random music, the first track stayed the original while the files were still being read.
- The choice of a file's first song was forgotten at the next start.
- A loud file and the sound effects together could crackle.
- A change of the music could click.
- Loading a state started the same music again.
- The preset STATUS LINE changed VIDEO, STATUS LINE for good.
- SIZE did nothing for a part that was joined to another one.
- A joined part went to another box when the first part of its own had nothing to show.

## 1.0

The first release.
