# Changes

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
