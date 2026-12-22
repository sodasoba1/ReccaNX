# Palettes

A `.pal` file holds the red, green and blue value of each of the 64 Famicom colors:
192 bytes. The port reads them from a folder named `palettes` next to the NRO, or from
`--palettes DIR` on a PC, and lists them under COLORS, PALETTE in the menu.

## In this folder

These two are computed by `port/video/palette.cpp`, and the menu already has them built
in. The files are here for other emulators, and as a start for your own.

| File | What it is |
|---|---|
| `PlayChoice-10.pal` | the RGB picture chip (RP2C03) of Nintendo's PlayChoice-10 arcade machine |
| `NTSC TV.pal` | the Famicom's video signal, decoded with the standard NTSC formula |

## Made by others

Their pages do not say that the files may be passed on, so they are only linked here.
Download the ones you like and copy them into your own `palettes` folder.

| Palette | Where to get it |
|---|---|
| FirebrandX: Smooth, PVM Style D93, Composite Direct, NES Classic and others | <http://www.firebrandx.com/nespalette.html> |
| Wavebeam | <https://wavebeam.blogspot.com/2017/03/wavebeam-nes-palette.html> |
| Pixeltao CXA | <https://pixeltao.itch.io/pixeltao-cxa-nes-palette> |
| Pixeltao CRT | <https://pixeltao.itch.io/pixeltao-crt-nes-palette> |
| nesdev wiki: 2C02, 2C02G, 2C03, 2C07 | <https://www.nesdev.org/wiki/PPU_palettes> |

To make your own, [palgen-persune](https://github.com/Gumball2415/palgen-persune)
(MIT-0) computes `.pal` files from the video signal, with settings for hue, saturation
and brightness.
