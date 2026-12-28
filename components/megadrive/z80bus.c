// The Z80 and what it can reach
#include <string.h>
#include "md.h"

static uint32_t bus_read(uint32_t a);
static void bus_write(uint32_t a, uint32_t v);
static int32_t int_from, int_to;        // INT is low between these, in Z80 clocks

#define Z80_READ(z, a) ((a) < 0x4000 ? md.zram[(a) & 0x1fff] : bus_read(a))
#define Z80_WRITE(z, a, v) do { if ((a) < 0x4000) md.zram[(a) & 0x1fff] = (v); else bus_write(a, v); } while (0)
#define Z80_CONTEND(z, a) ((void)0)
#define Z80_IDLE(z, a, n) ((z)->t += (n))
#define Z80_IN(z, a) ((z)->t += 4, (uint8_t)0xff)
#define Z80_OUT(z, a, v) ((void)(v), (z)->t += 4)
#include "z80_core.h"

static int32_t to_68k(int32_t t) { return t * 15 / 7; }
static int32_t to_z80(int32_t t) { return t * 7 / 15; }

static uint32_t bus_read(uint32_t a)
{
    if (a >= 0x8000) {
        md.z80.t += 3;                          // it waits for the other bus
        a = md.zbank | (a & 0x7fff);
        const uint16_t *p = md.rmap[a >> 16];
        return p ? ((const uint8_t *)p)[(a & 0xffff) ^ 1] : a >> 16 == 0xa0 ? 0xff : md_read8(a);
    }
    if (a < 0x6000) return sound_fm_status(to_68k(md.z80.t));
    return 0xff;
}

static void bus_write(uint32_t a, uint32_t v)
{
    if (a >= 0x8000) {
        md.z80.t += 3;
        a = md.zbank | (a & 0x7fff);
        if (a >= 0xe00000) ((uint8_t *)md.ram)[(a & 0xffff) ^ 1] = v;
        else if (a >> 16 != 0xa0) md_write8(a, v);
    } else if (a < 0x6000) {
        sound_fm_write(to_68k(md.z80.t), a & 3, v);
    } else if (a < 0x6100) {
        md.zbank = (md.zbank >> 1 | (v & 1) << 23) & 0xff8000;
    } else if (a >= 0x7f00 && a < 0x7f20 && (a & 0x18) == 0x10) {
        sound_psg_write(to_68k(md.z80.t), v);
    }
}

void zbus_init(void) { z80_init_tables(); }

void zbus_reset(void)
{
    const int32_t t = md.z80.t;
    z80_reset(&md.z80);
    md.z80.t = t;
    md.zbank = 0;
}

static void go(int32_t until)
{
    z80_t *z = &md.z80;
    if (z->t >= int_to) int_from = int_to = INT32_MAX;
    if (int_from != INT32_MAX && until > int_from) {
        z80_run(z, int_from);
        const int32_t end = until < int_to ? until : int_to;
        while (z->t < end) {                    // until it is taken; then not again
            if (z80_interrupt(z)) { int_from = int_to = INT32_MAX; break; }
            z80_step(z);
        }
    }
    z80_run(z, until);
}

void zbus_run(int32_t t)
{
    t = to_z80(t);
    if (t <= md.z80.t) return;
    if (md.zbusreq || md.zreset) md.z80.t = t;  // it stands still
    else go(t);
}

void zbus_interrupt(int32_t from, int32_t to) { int_from = to_z80(from); int_to = to_z80(to); }

void zbus_end_frame(void)
{
    const int32_t frame = md.lines * 228;
    if (int_from != INT32_MAX) { int_from -= frame; int_to -= frame; }
    z80_rebase(&md.z80, frame);
}

uint32_t zbus_read(uint32_t a)
{
    zbus_run(md.cpu.t);
    a &= 0x7fff;
    if (a < 0x4000) return md.zram[a & 0x1fff];
    return a < 0x6000 ? sound_fm_status(md.cpu.t) : 0xff;
}

void zbus_write(uint32_t a, uint32_t v)
{
    zbus_run(md.cpu.t);
    a &= 0x7fff;
    if (a < 0x4000) md.zram[a & 0x1fff] = v;
    else if (a < 0x6000) sound_fm_write(md.cpu.t, a & 3, v);
    else if (a < 0x6100) md.zbank = (md.zbank >> 1 | (v & 1) << 23) & 0xff8000;
    else if (a >= 0x7f00) md_write8(0xc00000 | (a & 0x1f), v);
}

void zbus_state(md_part_t part)
{
    part(&int_from, sizeof int_from);
    part(&int_to, sizeof int_to);
}
