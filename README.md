# md-touch4

**A Mega Drive emulator on a 4.3" touch screen, with on-screen controls.**

> Work in progress: just started (2026-12-26). There is no firmware yet, and how fast it will run is still to be measured.

## The idea

A Waveshare [ESP32-P4-WIFI6-Touch-LCD-4.3](https://docs.waveshare.com/ESP32-P4-WIFI6-Touch-LCD-4.3) runs a Mega Drive emulator written from scratch for this project:

- **68000 and Z80** processors, the graphics chip (VDP), and the **YM2612** FM and **SN76489** sound chips.
- **480 x 800 screen, either way up:** upright, the 320 x 224 picture is 480 x 336 with a touch D-pad and buttons below it; on its side it is 640 x 448, best with a joypad.
- **Sound** through the board's own codec and speaker connector.
- Games loaded from the SD card.
- Later, a USB joypad in the board's USB OTG socket.

No games are included. The console needs no system ROM.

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
