# md-touch4 - working notes for Claude

A **Mega Drive emulator** on a **Waveshare ESP32-P4-WIFI6-Touch-LCD-4.3**, with on-screen touch controls.
Folder set up 2026-12-26, work to start 2026-12-27. The user's general preferences, machines and workflow
(branch + compare link, commit only when asked, tell before flashing) are in `~/.claude/CLAUDE.md`.

The user's rule for this project (2026-12-26): **write it all ourselves, as for the Spectrum** (`zx-touch7`): only
reference other emulators and docs, no copied cores. Games are the user's own and are never committed.

## Board (from Waveshare's page, 2026-12-26; NOTHING checked on the board or the schematic yet)
- ESP32-P4NRW32X: 32 MB PSRAM in the chip, 32 MB flash outside. ESP32-C6-MINI-1 for Wi-Fi 6 / BLE over SDIO.
- LCD 4.3" IPS 480 x 800 (portrait), MIPI DSI 2 lanes. Capacitive touch.
- ES8311 codec (sound out), ES7210 (microphones), two microphones, speaker on a GH 1.25 2-pin (8 ohm, 2 W).
- microSD over SDIO 3.0. 40-pin header: GPIO 2-5, 7, 8, 21, 22, 24, 25, 28-32, 34, 35, 37, 38, 46-52.
- Two USB-C: "USB TO UART" (power, flashing, console) and "USB OTG" (2.0 High Speed: for a joypad).
- Not stated there: chip revision, clock speed, LCD and touch controllers, refresh rate, amplifier, SD bus width.
- Schematic: https://files.waveshare.com/wiki/ESP32-P4-WIFI6-Touch-LCD-4.3/ESP32-P4-WIFI6-Touch-LCD-4.3-schematic.pdf
- Demos: https://github.com/waveshareteam/ESP32-P4-WIFI6-Touch-LCD-4.3 (copies go in `docs/waveshare/`, git-ignored)

## What to reuse from `D:\Github\Repos\zx-touch7` (our own code)
- `components/z80` with its tests (`test/z80/run.py`): a template with hooks for the machine.
- The menu, gfx, settings, files, fonts, touch joystick, PC link and `tools/link.py`; tests on the PC with Zig's clang.
- `D:\Github\Repos\vgm-soundcard` has an FM engine, but it is **ymfm, somebody else's**: at most to compare our YM2612
  with on the PC, not to build in.

## Open questions, first things to do
- Toolchain: which ESP-IDF supports this board's chip revision, and whether through PlatformIO.
- **Speed is the risk:** 68000 + Z80 + VDP + YM2612 at 50 (PAL) or 59.92 (NTSC) frames a second on two cores. Measure early.
- Which way up (user, 2026-12-26): **try landscape first, but measure things first**. 320 x 224 at 2x = 640 x 448, exact
  pixels; every frame has to be turned (the P4's PPA can scale and rotate in hardware: measure it). Only 80 pixels, about
  9 mm, are left at each side, so touch controls will lie over the picture: try how that feels. Portrait is the
  alternative: 1.5x = 480 x 336 (not a whole number: blend), no turning, 464 lines below for the controls.
- Can the LCD run at exactly the console's rate, as on zx-touch7?

## Plan
- [ ] Read the schematic, identify the chip revision, choose the toolchain
- [ ] Display, touch, sound: test pictures and tones
- [ ] 68000 core (our own), tested on the PC against public test suites
- [ ] VDP: planes, window, sprites, scrolling, DMA, interrupts
- [ ] Memory map, Z80 (from zx-touch7), pads: first games run on the PC, then on the board
- [ ] SN76489 and YM2612
- [ ] SD card, menu, on-screen controls
- [ ] USB joypad
