// The Mega Drive: one machine, plain C, no ESP32 code in it.
// Time is counted in 68000 clocks from the start of the frame (NTSC: 7.67 MHz). A line is 3420 / 7 of
// them. It starts where the V counter goes on: at the end of the picture part of the line before.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "m68k.h"
#include "z80.h"

#ifndef MD_HOT                  // code and data worth having in internal RAM
#define MD_HOT
#endif

enum { PAD_UP = 1, PAD_DOWN = 2, PAD_LEFT = 4, PAD_RIGHT = 8, PAD_B = 0x10, PAD_C = 0x20, PAD_A = 0x40, PAD_START = 0x80,
       PAD_Z = 0x100, PAD_Y = 0x200, PAD_X = 0x400, PAD_MODE = 0x800 };
enum { REGION_AUTO, REGION_JAPAN, REGION_USA, REGION_EUROPE };

#define MD_W 320
#define MD_H 240
#define SOUND_MAX 1100          // samples in a frame, at most (PAL: 966)

typedef struct {
    uint16_t *vram;             // 64 KB. This and the other memories hold words in the host's order,
    uint16_t cram[64];          // so byte a is at a ^ 1
    uint16_t vsram[64];         // 40 of them are there
    uint16_t vscroll[2];        // of whole planes: taken over where a line begins, so a change shows in the next
    uint16_t colours[3][64];    // RGB565: shadow, normal, highlight
    uint8_t reg[32];
    uint32_t addr;
    uint8_t code;
    bool pending;               // the first half of a command is in
    bool fill;                  // a DMA fill waits for its data
    uint16_t status;            // the sticky bits: sprite overflow and collision
    int32_t busy_until;         // of a fill or copy
    int32_t fifo_until;         // when all that was written will have gone to its place
    uint8_t fifo_each;          // clocks for the last of it
    int line;                   // V counter, 0 to 261 or 312
    int hint;                   // lines left until an H interrupt
    bool hint_due, vint_due;
    bool odd;                   // field, when interlaced
    uint16_t buffer;            // of reads
} vdp_t;

typedef struct {
    m68k_t cpu;
    const uint16_t *rmap[256];  // for each 64 KB of the 68000's space; NULL: a call
    uint16_t *wmap[256];
    uint16_t *ram;              // 64 KB
    uint16_t *rom;
    uint32_t rom_size;
    bool pal;
    uint8_t version;            // what A10001 says
    int lines;                  // 262 or 313
    int32_t frame_t;            // the length of a frame

    z80_t z80;
    uint8_t *zram;              // 8 KB
    uint32_t zbank;
    bool zbusreq, zreset;       // the 68000 has asked for the bus; it holds the Z80 in reset

    uint8_t io_data[3], io_ctrl[3];
    uint16_t pad[2];            // buttons down, PAD_
    bool six[2];                // a six button pad
    uint8_t pad_step[2];
    int32_t pad_t[2];           // of the last step

    uint8_t *sram;              // battery memory, or NULL
    uint32_t sram_from, sram_to;
    bool sram_on, sram_dirty;
    bool eeprom;                // it is serial memory: eeprom.c
    uint8_t bank[8];            // 512 KB each, of large cartridges

    // From here on not part of a saved state
    uint16_t *frame;            // where to draw: MD_W x MD_H, or NULL
    int width, height;          // of the picture in this frame
    int16_t sound[2 * SOUND_MAX];
    int sound_n;
} md_t;

extern md_t md;
extern vdp_t vdp;

typedef struct {                // from the caller, kept
    uint16_t *ram, *vram;       // 64 KB each: quick memory
    uint8_t *zram;              // 8 KB: the same
    uint8_t *sram;              // 64 KB
} md_memory_t;

void md_init(const md_memory_t *m);
// Turns a file into a ROM in place (byte order, and .smd to plain). Its size, or 0: not a game
size_t md_prepare_rom(uint8_t *file, size_t size);
void md_insert(uint16_t *rom, size_t size, int region);     // and switch on
void md_reset(void);
void md_frame(uint16_t *frame);
void md_game_name(char out[49]);
// Have the sound made elsewhere: wait returns when the last frame's is done; start then has sound_play
// called for the next. Without these it is made in md_frame, into md.sound
void sound_set_player(void (*wait)(void), void (*start)(void));
int sound_play(int16_t *out);                               // how many pairs
int md_sound_rate_set(double frames_per_second, int rate);  // how quick frames are shown, and the DAC's rate

// The state of a running game, between two frames: all but the ROM and the battery memory. Only for this same build and game.
// The sound chips are a part of their own, for where another core plays them. Each returns its size; to or from NULL: only that
size_t md_state_save(uint8_t *to);
size_t md_state_load(const uint8_t *from);                  // after md_insert
size_t md_sound_state_save(uint8_t *to);
size_t md_sound_state_load(const uint8_t *from);

// Inside: between the files
typedef void (*md_part_t)(void *p, size_t n);               // called for each piece of the state
void zbus_state(md_part_t part);
void eeprom_state(md_part_t part);
void sound_state(md_part_t part);
void sound_chips_state(md_part_t part);
uint32_t md_read16(uint32_t a);
uint32_t md_read8(uint32_t a);
void md_write16(uint32_t a, uint32_t v);
void md_write8(uint32_t a, uint32_t v);

bool eeprom_insert(const char *serial, bool serial_memory);     // does this game have one?
void eeprom_write(uint32_t a, uint32_t v);
uint32_t eeprom_read(uint32_t a);

void vdp_init(void);
void vdp_reset(void);
uint32_t vdp_read_data(void);
uint32_t vdp_read_status(void);
uint32_t vdp_read_hv(void);
void vdp_write_data(uint32_t v);
void vdp_write_control(uint32_t v);
void vdp_draw_line(int line, uint16_t *out);
void vdp_update_irq(void);
void vdp_iack(int level);

void zbus_init(void);
void zbus_reset(void);
void zbus_run(int32_t t);               // the Z80, up to a time of the 68000's
void zbus_interrupt(int32_t from, int32_t to);
void zbus_end_frame(void);
uint32_t zbus_read(uint32_t a);         // the Z80's space, from the 68000
void zbus_write(uint32_t a, uint32_t v);

void sound_init(void);
void sound_reset(void);
void sound_fm_reset(int32_t t);          // the FM chip alone
void sound_fm_write(int32_t t, int port, uint32_t v);
uint32_t sound_fm_status(int32_t t);
void sound_psg_write(int32_t t, uint32_t v);
void sound_end_frame(int32_t frame_t);  // leaves md.sound
