![md-touch4: a Mega Drive emulator on a 4.3" ESP32-P4 touch screen](docs/banner.png)

# md-touch4

**A Mega Drive emulator on a 4.3" touch screen, with on-screen controls.**

Games run at the console's full speed, 59.92 frames a second (or 50 for European ones), with FM sound.

| | |
|---|---|
| ![A game with the touch controls over it](docs/controls.png) | ![The menu bar over a game](docs/menu.png) |
| ![A platform game without the touch controls](docs/platformer.png) | ![A spinning ring of doughnuts](docs/donut.png) |

Straight from the board's screen. The games shown are free samples that come with [SGDK](https://github.com/Stephane-D/SGDK).

## What it does

A Waveshare [ESP32-P4-WIFI6-Touch-LCD-4.3](https://docs.waveshare.com/ESP32-P4-WIFI6-Touch-LCD-4.3) runs a Mega Drive emulator written from scratch for this project:

- **68000 and Z80** processors, the graphics chip (VDP), and the **YM2612** FM and **SN76489** sound chips.
- The 320 x 224 picture at exactly twice its size, 640 x 448, with a touch D-pad and buttons over it (three or six buttons).
- **Games from the SD card**: put `.md`, `.bin`, `.gen` or `.smd` files in a folder `games`. Touch the middle of the screen for the menu.
- **Real buttons**, if you wire them to the 40 pin header: see below.
- Battery saves, kept next to the game as `.srm`.
- **On a battery**: its charge shows in the menu. This board restarts when USB is unplugged; the game then goes on by itself, from at most some 10 seconds before.
- Sound through the board's own codec and speaker connector.

Still to come: a handheld with a 3D printed case, and a USB joypad. No games are included. The console needs no system ROM.

![The Settings page](docs/settings.png)

## Real buttons

Each button goes from its pin to GND, with no other parts. The header has the Raspberry Pi's layout, so a Pi breakout board helps; its labels are in the last column.

| Button | GPIO | Pi label | | Button | GPIO | Pi label |
|---|---|---|---|---|---|---|
| Up | 3 | 17 | | X | 29 | 10 |
| Down | 4 | 27 | | Y | 30 | 9 |
| Left | 5 | 18 | | Z | 31 | 11 |
| Right | 28 | 22 | | Start | 52 | 26 |
| A | 49 | 6 | | Mode | 32 | 12 |
| B | 50 | 13 | | Menu | 22 | 24 |
| C | 51 | 19 | | | | |

Pressing one hides the touch controls; touching the screen brings them back. In the menu the D-pad moves, A, C or Start chooses, B goes back, and Menu opens and closes it. The pins have been tested on the board, but not yet with real switches.

## Building

With ESP-IDF 6.1 or newer, for chip revision 3 of the ESP32-P4: `idf.py build flash`. On this project's own PC: `tools/idf.ps1`.

## Hardware

From Waveshare's documentation:

| | |
|---|---|
| Board | Waveshare ESP32-P4-WIFI6-Touch-LCD-4.3 (ESP32-P4, 32 MB PSRAM, 32 MB flash) |
| Screen | 4.3" IPS, 480 x 800, MIPI DSI (2 lanes), capacitive touch |
| Sound | ES8311 codec, connector for an 8 ohm 2 W speaker |
| Storage | microSD card |
| USB | USB-C to serial (power, flashing, console), and USB-C OTG 2.0 High Speed |

## Licence

MIT, see [LICENSE](LICENSE). Mega Drive is a trademark of Sega, who have nothing to do with this project.
