# md-touch4

**A Mega Drive emulator on a 4.3" touch screen, with on-screen controls.**

Games run at the console's full speed, 59.92 frames a second (or 50 for European ones), with FM sound.

## What it does

A Waveshare [ESP32-P4-WIFI6-Touch-LCD-4.3](https://docs.waveshare.com/ESP32-P4-WIFI6-Touch-LCD-4.3) runs a Mega Drive emulator written from scratch for this project:

- **68000 and Z80** processors, the graphics chip (VDP), and the **YM2612** FM and **SN76489** sound chips.
- The 320 x 224 picture at exactly twice its size, 640 x 448, with a touch D-pad and buttons over it (three or six buttons).
- **Games from the SD card**: put `.md`, `.bin`, `.gen` or `.smd` files in a folder `games`. Touch the middle of the screen for the menu.
- Battery saves, kept next to the game as `.srm`.
- Sound through the board's own codec and speaker connector.

Still to come: a USB joypad. No games are included. The console needs no system ROM.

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
