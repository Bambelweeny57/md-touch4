# md-touch4 - working notes for Claude

A **Mega Drive emulator** on a **Waveshare ESP32-P4-WIFI6-Touch-LCD-4.3**, with on-screen touch controls.
Started 2026-12-27; games run at full speed since that day. The user's general preferences, machines and workflow
(branch + compare link, commit only when asked, tell before flashing) are in `~/.claude/CLAUDE.md`.

The user's rule for this project (2026-12-26): **write it all ourselves, as for the Spectrum** (`zx-touch7`): only
reference other emulators and docs, no copied cores. Games are the user's own and are never committed.

## Board (measured and from the schematic, 2026-12-27; pins in `main/board.h`)
- ESP32-P4 **rev 3.2**, two cores at 400 MHz, 32 MB PSRAM at 250 MHz, 32 MB flash. The user's board is on **COM16**
  ("USB TO UART" socket), console at **2,000,000 baud**. ESP32-C6 for Wi-Fi: unused.
- LCD ST7701, 480 x 800, MIPI DSI. Our timing gives **59.922 Hz** (the console: 59.923); 50 Hz games 49.692 Hz. Vsync keeps the time.
- Touch GT911, sound ES8311 + amplifier, microSD on SDMMC slot 0 at 40 MHz. The user confirmed the picture is the right way up.
- Schematic, demos: `docs/waveshare/` (git-ignored; from waveshare.com and github.com/waveshareteam).

## How it works
- `components/m68k`, `components/z80`: CPU cores as templates with hooks. `components/megadrive`: the machine, plain C, no ESP32 code
  (`md.c` bus and frame loop, `vdp.c`, `z80bus.c`, `fm.c` YM2612, `psg.c`, `sound.c`, `eeprom.c` serial save memory by serial number).
- Core 1 runs `md_frame`. Core 0: show task (PPA turns and doubles the picture, 7 ms with the controls), sound task (plays the
  frame's list of FM/PSG writes, 2-6 ms), touch/menu, PC link. Show has the higher priority: it lets the next frame begin.
- A game takes 7-13 ms of the 16.7 on core 1. Tested 2026-12-27: no late frames, no sound gaps, also in the heavy ones.
- Saves: `<game>.srm` next to the game, written when the menu opens or the game changes. Settings: `/sd/md-touch4.cfg`.

## Handheld (the user's plan, 2026-12-27): stripboard first, then a PCB on the 40 pin header, in a 3D printed shell
- `main/buttons.c`: 13 buttons from header pins to GND, pins in `main/board.h` (with why not the others). No parts but the switches.
  They also work the menu (A/C/START choose, B back, MENU opens and closes). A real button hides the touch controls, a finger brings
  them back; the bar's Controls button turns them off for good. All 13 pins tested with `tools/link.py wire PIN`, not yet with switches.
- The header has the Raspberry Pi's layout, so a Pi breakout board fits. Pi label for each button: UP 17, DOWN 27, LEFT 18, RIGHT 22,
  MENU 24, A 6, B 13, C 19, START 26, X 10, Y 9, Z 11, MODE 12.
- The board has a battery socket, charger, 5 V booster, power button and battery voltage on GPIO20 (1/3 of it). The header's 5V is
  before the power switch: it seems to stay on when the board is off. From the schematic, not measured.
- The OTG socket cannot power a pad. The user has a DualShock 4 (054C:09CC); the header's 5V, DM, DP and GND would do for a USB-A socket.

## Timing that games depend on (found the hard way: do not "simplify")
- The H interrupt counter also counts line 0, and the vertical scroll is latched where a line begins (Beast, OutRun, FIFA, Galahad).
- The V flag shows 28 clocks before the interrupt (Ex-Mutants). An irq caused by a register write comes one instruction later, and
  the VDP clears the higher pending one, whichever the CPU took (Fatal Rewind). The write FIFO makes the 68000 wait (same game).
- A11100: only one bit is real, the rest is the next instruction's word (Double Dragon, Shadow of the Beast).

## Tools and tests
- Firmware: `tools/idf.ps1` (ESP-IDF 6.1.1 in `D:/Github/Tools/esp-idf-6.1.1`); PlatformIO's IDF does not know this chip.
  Deleting `sdkconfig` makes for a full rebuild: only after changing `sdkconfig.defaults`.
- `tools/link.py` (run games, press buttons, screenshots over the cable), `tools/profile.py` (where core 1's time goes), `tools/log.py`.
- `test/m68k/run.py` (SingleStepTests: 127 of 127 files pass; address error frames are not checked), `test/fm/run.py` (against ymfm, PC only),
  `test/megadrive/run.py` (one game), `test/megadrive/all.py` (all games, contact sheets in `build/`).
- Look (user, 2026-12-27): black glass and silver, no Spectrum stripes. `tools/logo.py` draws the MEGA DRIVE / GENESIS logos (our own
  lettering, not Sega's) into `main/logo.bin`, `tools/banner.py` the README's banner (screenshots there: free SGDK samples only); the controls are drawn in `main/controls.c`.
- `games/` holds the user's games, `roms/` free samples: both git-ignored.

## What to reuse from `D:\Github\Repos\zx-touch7` (our own code)
- `components/z80` with its tests (`test/z80/run.py`): a template with hooks for the machine.
- The menu, gfx, settings, files, fonts, touch joystick, PC link and `tools/link.py`; tests on the PC with Zig's clang.
- `D:\Github\Repos\vgm-soundcard` has an FM engine, but it is **ymfm, somebody else's**: at most to compare our YM2612
  with on the PC, not to build in.

## Not done
- [ ] Handheld: real switches, the PCB, the shell, a battery gauge. USB joypad (needs a USB-A socket on the header); second player
- [ ] FX Unit Yuki and Pier Solar do not start (homebrew with their own cartridge hardware). Zany Golf: no sound heard yet in its menus
- [ ] FM: CSM mode, the first model's DAC step around zero; SSG-EG differs from ymfm in rare shapes
- [ ] 68000: trace mode, exact address error frames. VDP: sprites one line late as on the chip, changes in the middle of a line
- [ ] The user finds picture and sound very smooth (2026-12-27). Not yet judged: the feel of the controls over the picture, 50 Hz games on this LCD
