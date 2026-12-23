# Menu font and logo

| File | What it is |
|---|---|
| `Rajdhani-Bold-latin.ttf` | Rajdhani Bold by Indian Type Foundry, cut down to Latin letters, digits and signs. License: `OFL.txt` |
| `fonts/` | more fonts for the overlay, whole and unchanged: Orbitron, Russo One, Bebas Neue and Press Start 2P; and in Latin letters VT323, Silkscreen, Audiowide, Oxanium, Share Tech Mono and Bungee, each with its own license file (all SIL Open Font License 1.1) |
| `logo.png` | two masks: opacity is the shape, white is the inner outline. The menu colors both |

`python3 tools/embed_ui_assets.py` writes them into `port/platform/ui_assets.cpp`, which
is what the program uses. Run it after changing a file here.
