#include <string.h>
#include "md.h"

md_t md MD_HOT;

#define M68K_READ16(c, a)  (md.rmap[(a) >> 16] ? md.rmap[(a) >> 16][((a) & 0xffff) >> 1] : md_read16(a))
#define M68K_READ8(c, a)   (md.rmap[(a) >> 16] ? ((const uint8_t *)md.rmap[(a) >> 16])[((a) & 0xffff) ^ 1] : md_read8(a))
#define M68K_WRITE16(c, a, v) do { uint16_t *p_ = md.wmap[(a) >> 16]; \
    if (p_) p_[((a) & 0xffff) >> 1] = (v); else md_write16(a, v); } while (0)
#define M68K_WRITE8(c, a, v) do { uint8_t *p_ = (uint8_t *)md.wmap[(a) >> 16]; \
    if (p_) p_[((a) & 0xffff) ^ 1] = (v); else md_write8(a, v); } while (0)
#define M68K_TAS_WRITE(c, a, v) ((void)(v))     // the bus does not do its read-modify-write
#define M68K_RESET(c) md_reset_line()
#define M68K_IACK(c, level) vdp_iack(level)
static void md_reset_line(void);
#include "m68k_core.h"

static void md_reset_line(void) { zbus_reset(); }

// ---- Pads

// A pad answers according to its TH line; a six button one also counts how often that changed
static uint32_t pad_read(int n)
{
    const uint32_t up = ~md.pad[n];                 // a line is low when its button is down
    const bool th = !(md.io_ctrl[n] & 0x40) || md.io_data[n] & 0x40;
    if (md.six[n] && md.cpu.t - md.pad_t[n] > 12000) md.pad_step[n] = 0;        // it forgets after 1.5 ms
    const int step = md.six[n] ? md.pad_step[n] : 0;
    if (th) return 0x40 | (step == 3 ? (up & 0x30) | (up >> 8 & 15) : (up & 0x3f));
    const uint32_t a_start = up >> 2 & 0x30;
    return a_start | (step == 3 ? 0 : step == 4 ? 15 : (up & 3));
}

static void pad_write(int n, uint32_t v)
{
    const uint32_t old = md.io_data[n];
    md.io_data[n] = v;
    if (!md.six[n]) return;
    if (md.cpu.t - md.pad_t[n] > 12000) md.pad_step[n] = 0;
    if (old & 0x40 && !(v & 0x40)) md.pad_step[n]++;    // steps are counted where TH falls
    md.pad_t[n] = md.cpu.t;
}

static uint32_t io_read(uint32_t a)
{
    const int r = a >> 1 & 15;
    switch (r) {
    case 0: return md.version;
    case 1: case 2: case 3: {
        const uint32_t in = r < 3 ? pad_read(r - 1) : 0x7f, out = md.io_ctrl[r - 1] | 0x80;
        return (md.io_data[r - 1] & out) | (in & ~out);
    }
    case 4: case 5: case 6: return md.io_ctrl[r - 4];
    case 7: case 10: case 13: return 0xff;          // serial: nothing there
    default: return 0;
    }
}

static void io_write(uint32_t a, uint32_t v)
{
    const int r = a >> 1 & 15;
    if (r == 1 || r == 2) pad_write(r - 1, v);
    else if (r == 3) md.io_data[2] = v;
    else if (r >= 4 && r <= 6) md.io_ctrl[r - 4] = v;
}

// ---- Cartridge

static void map_rom(void)
{
    for (int i = 0; i < 64; i++) {
        const uint32_t at = md.bank[i >> 3] * 0x80000u + (i & 7) * 0x10000u;
        // A last part of less than 64 KB goes through md_read
        md.rmap[i] = at + 0x10000 <= md.rom_size ? md.rom + at / 2 : NULL;
    }
    if (md.sram_on)
        for (uint32_t i = md.sram_from >> 16; i <= md.sram_to >> 16; i++) md.rmap[i] = NULL;
}

static uint32_t cart_read8(uint32_t a)
{
    if (md.sram_on && a >= md.sram_from && a <= md.sram_to) return md.eeprom ? eeprom_read(a) : md.sram[a & 0xffff];
    const uint32_t at = md.bank[a >> 19 & 7] * 0x80000u + (a & 0x7ffff);
    return at < md.rom_size ? ((const uint8_t *)md.rom)[at ^ 1] : 0xff;
}

// ---- The 68000's space, where it is not plain memory

static uint32_t md_code16(uint32_t a)
{
    const uint16_t *p = md.rmap[a >> 16 & 0xff];
    return p ? p[(a & 0xffff) >> 1] : 0;
}

uint32_t md_read8(uint32_t a)
{
    if (a < 0x400000) return cart_read8(a);
    switch (a >> 16) {
    case 0xa0: return zbus_read(a & 0xffff);
    case 0xa1:
        if (a < 0xa10020) return io_read(a);
        if ((a & 0xff00) == 0x1100) {
            // Only bit 8 of the word is there. The others are what was on the bus last: the next instruction
            const uint32_t left = md_code16(md.cpu.pc);
            if (a & 1) return left & 0xff;
            zbus_run(md.cpu.t);
            return (left >> 8 & 0xfe) | !(md.zbusreq && !md.zreset);
        }
        return 0;
    }
    if (a >= 0xe00000) return ((const uint8_t *)md.ram)[(a & 0xffff) ^ 1];
    if (a >= 0xc00000) {
        const uint32_t v = md_read16(a & ~1u);
        return a & 1 ? v & 0xff : v >> 8;
    }
    return 0xff;
}

uint32_t md_read16(uint32_t a)
{
    if (a >= 0xe00000) return md.ram[(a & 0xffff) >> 1];
    if (a >= 0xc00000) {
        switch (a >> 2 & 7) {
        case 0: return vdp_read_data();
        case 1: return vdp_read_status();
        case 2: case 3: return vdp_read_hv();
        default: return 0xffff;
        }
    }
    if (a >> 16 == 0xa0) { const uint32_t v = md_read8(a); return v << 8 | v; }     // its bus has 8 bits
    if (a >> 8 == 0xa100) { const uint32_t v = md_read8(a | 1); return v << 8 | v; }
    return md_read8(a) << 8 | md_read8(a + 1);
}

static void set_zbus(uint32_t v) { zbus_run(md.cpu.t); md.zbusreq = v & 1; }
static void set_zreset(uint32_t v)
{
    zbus_run(md.cpu.t);
    const bool on = !(v & 1);
    if (on && !md.zreset) { zbus_reset(); sound_fm_reset(md.cpu.t); }     // one wire for both: games end their music with it
    md.zreset = on;
}

void md_write8(uint32_t a, uint32_t v)
{
    v &= 0xff;
    if (a < 0x400000) {
        if (!md.sram_on || a < md.sram_from || a > md.sram_to) return;
        if (md.eeprom) {
            eeprom_write(a, v);
        } else if (md.sram[a & 0xffff] != v) {
            md.sram[a & 0xffff] = v;
            md.sram_dirty = true;
        }
        return;
    }
    switch (a >> 16) {
    case 0xa0: zbus_write(a & 0xffff, v); return;
    case 0xa1:
        if (a < 0xa10020) { if (a & 1) io_write(a, v); }
        else if ((a & 0xff00) == 0x1100) { if (!(a & 1)) set_zbus(v); }
        else if ((a & 0xff00) == 0x1200) { if (!(a & 1)) set_zreset(v); }
        else if ((a & 0xff00) == 0x3000 && a & 1) {
            const int r = a >> 1 & 7;
            if (r == 0) md.sram_on = v & 1;
            else if (md.rom_size > 0x400000) md.bank[r] = v & 0x3f;
            map_rom();
        }
        return;
    }
    if (a >= 0xe00000) { ((uint8_t *)md.ram)[(a & 0xffff) ^ 1] = v; return; }
    if (a >= 0xc00000) {
        if ((a & 0x1f) >= 0x10 && (a & 0x1f) < 0x18) { if (a & 1) sound_psg_write(md.cpu.t, v); }
        else md_write16(a & ~1u, v << 8 | v);
    }
}

void md_write16(uint32_t a, uint32_t v)
{
    v &= 0xffff;
    if (a >= 0xe00000) { md.ram[(a & 0xffff) >> 1] = v; return; }
    if (a >= 0xc00000) {
        switch (a >> 2 & 7) {
        case 0: vdp_write_data(v); return;
        case 1: vdp_write_control(v); return;
        case 4: case 5: sound_psg_write(md.cpu.t, v & 0xff); return;
        }
        return;
    }
    if (a >> 16 == 0xa0) { md_write8(a, v >> 8); return; }
    if (a >> 8 == 0xa100 || a >> 8 == 0xa130) { md_write8(a | 1, v); return; }
    if (a >> 8 == 0xa111 || a >> 8 == 0xa112) { md_write8(a, v >> 8); return; }
    md_write8(a, v >> 8);
    md_write8(a + 1, v);
}

// ---- Switching on

void md_init(const md_memory_t *m)
{
    memset(&md, 0, sizeof md);
    md.ram = m->ram;
    md.zram = m->zram;
    vdp.vram = m->vram;
    md.sram = m->sram;
    m68k_init_tables();
    vdp_init();
    zbus_init();
    sound_init();
}

size_t md_prepare_rom(uint8_t *f, size_t size)
{
    if (size < 0x400) return 0;
    if (size % 0x4000 == 512 && f[8] == 0xaa && f[9] == 0xbb) {     // .smd: 16 KB blocks, odd bytes first
        size -= 512;
        static uint8_t block[0x4000];
        for (size_t at = 0; at + 0x4000 <= size; at += 0x4000) {
            memcpy(block, f + 512 + at, 0x4000);
            for (int i = 0; i < 0x2000; i++) {
                f[at + 2 * i + 1] = block[i];
                f[at + 2 * i] = block[0x2000 + i];
            }
        }
    }
    size &= ~(size_t)1;
    for (size_t i = 0; i < size; i += 2) { const uint8_t v = f[i]; f[i] = f[i + 1]; f[i + 1] = v; }
    const uint16_t *w = (const uint16_t *)f;
    const uint32_t pc = w[2] << 16 | w[3];
    return pc < size && !(pc & 1) ? size : 0;
}

static uint8_t rom8(uint32_t a) { return a < md.rom_size ? ((const uint8_t *)md.rom)[a ^ 1] : 0; }
static uint32_t rom32(uint32_t a) { return (uint32_t)rom8(a) << 24 | rom8(a + 1) << 16 | rom8(a + 2) << 8 | rom8(a + 3); }

void md_game_name(char out[49])
{
    int n = 0;
    for (int from = 0x150; from >= 0x120 && !n; from -= 0x30)       // abroad, else at home
        for (int i = 0; i < 48; i++) {
            const uint8_t ch = rom8(from + i);
            if (ch > ' ' && ch < 127) out[n++] = ch;
            else if (n && out[n - 1] != ' ') out[n++] = ' ';
        }
    while (n && out[n - 1] == ' ') n--;
    out[n] = 0;
}

static int choose_region(void)
{
    bool j = false, u = false, e = false;
    for (int i = 0; i < 3; i++) {
        const char ch = rom8(0x1f0 + i);
        if (ch == 'J') j = true;
        else if (ch == 'U') u = true;
        else if (ch == 'E') e = true;
        else if (i == 0 && ((ch >= '0' && ch <= '9') || (ch >= 'A' && ch <= 'F'))) {    // or a digit, a bit for each
            const int bits = ch <= '9' ? ch - '0' : ch - 'A' + 10;
            j |= bits & 1;
            u |= bits & 4;
            e |= bits & 8;
        }
    }
    return u ? REGION_USA : j ? REGION_JAPAN : e ? REGION_EUROPE : REGION_USA;
}

void md_insert(uint16_t *rom, size_t size, int region)
{
    md.rom = rom;
    md.rom_size = size;
    if (region == REGION_AUTO) region = choose_region();
    md.pal = region == REGION_EUROPE;
    md.version = 0x20 | (region != REGION_JAPAN ? 0x80 : 0) | (md.pal ? 0x40 : 0);
    md.lines = md.pal ? 313 : 262;
    md.frame_t = md.lines * 3420 / 7;

    // Battery memory, as the header says; if that is not there, none
    md.sram_from = 1;
    md.sram_to = 0;
    if (rom8(0x1b0) == 'R' && rom8(0x1b1) == 'A') {
        const uint32_t from = rom32(0x1b4), to = rom32(0x1b8);
        if (from >= 0x200000 && to < 0x400000 && to >= from && to - from < 0x10000) {
            md.sram_from = from & ~1u;
            md.sram_to = to | 1;
        }
    }
    char serial[12];
    for (int i = 0; i < 11; i++) serial[i] = rom8(0x183 + i);
    serial[11] = 0;
    md.eeprom = eeprom_insert(serial, rom8(0x1b0) == 'R' && rom8(0x1b1) == 'A' && rom8(0x1b2) == 0xe8);
    if (!strncmp(serial, "T-50286", 7)) { md.sram_from = 0x200000; md.sram_to = 0x203fff; }    // Buck Rogers does not say so
    if (md.eeprom) { md.sram_from = 0x200000; md.sram_to = 0x200001; }
    md.sram_on = md.sram_from < md.sram_to && (md.eeprom || md.rom_size <= md.sram_from);
    md.sram_dirty = false;
    memset(md.ram, 0, 0x10000);
    memset(vdp.vram, 0, 0x10000);
    md_reset();
}

static void map_all(void)
{
    for (int i = 0; i < 256; i++) { md.rmap[i] = NULL; md.wmap[i] = NULL; }
    map_rom();
    for (int i = 0xe0; i < 256; i++) { md.rmap[i] = md.ram; md.wmap[i] = md.ram; }
}

void md_reset(void)
{
    for (int i = 0; i < 8; i++) md.bank[i] = i;
    map_all();
    for (int i = 0; i < 3; i++) md.io_data[i] = md.io_ctrl[i] = 0;
    md.pad_step[0] = md.pad_step[1] = 0;
    md.zbusreq = false;
    md.zreset = true;
    memset(md.zram, 0, 0x2000);
    vdp_reset();
    zbus_reset();
    sound_reset();
    md.cpu.t = 0;
    m68k_reset(&md.cpu);
}

// ---- A frame

enum { DRAW_AT = 150, VINT_AT = 110, VFLAG_BEFORE = 28 };  // clocks into the line: the picture starts, V interrupt

static void run(int32_t until)
{
    m68k_run(&md.cpu, until);
    zbus_run(until);
}

void md_frame(uint16_t *frame)
{
    md.frame = frame;
    md.width = vdp.reg[12] & 1 ? 320 : 256;
    md.height = vdp.reg[1] & 8 ? 240 : 224;
    const int height = md.height;
    vdp.odd = !vdp.odd;
    for (int line = 0; line < md.lines; line++) {
        const int32_t start = line * 3420 / 7, end = (line + 1) * 3420 / 7;
        vdp.line = line;
        vdp.vscroll[0] = vdp.vsram[0];
        vdp.vscroll[1] = vdp.vsram[1];
        if (line == 0) vdp.hint = vdp.reg[10];
        if (line <= height) {                   // the line before has ended, that before the picture as well
            if (--vdp.hint < 0) {
                vdp.hint = vdp.reg[10];
                vdp.hint_due = true;
                vdp_update_irq();
            }
        } else {
            vdp.hint = vdp.reg[10];
        }
        if (line < height) {
            run(start + DRAW_AT);
            if (frame) vdp_draw_line(line, frame + line * MD_W);
        } else if (line == height) {
            run(start + VINT_AT - VFLAG_BEFORE);    // a program that waits for the flag can see it before
            vdp.vint_due = true;                    // the interrupt takes it away
            run(start + VINT_AT);
            vdp_update_irq();
            zbus_interrupt(start + VINT_AT, end + VINT_AT);
        }
        run(end);
    }
    sound_end_frame(md.frame_t);
    zbus_end_frame();
    md.cpu.t -= md.frame_t;
    vdp.busy_until = vdp.busy_until > md.frame_t ? vdp.busy_until - md.frame_t : 0;
    vdp.fifo_until = vdp.fifo_until > md.frame_t ? vdp.fifo_until - md.frame_t : 0;
    for (int i = 0; i < 2; i++) md.pad_t[i] -= md.frame_t;
}

// ---- A saved state

static uint8_t *state_at;
static size_t state_size;
static void part_size(void *p, size_t n) { (void)p; state_size += n; }
static void part_save(void *p, size_t n) { memcpy(state_at + state_size, p, n); state_size += n; }
static void part_load(void *p, size_t n) { memcpy(p, state_at + state_size, n); state_size += n; }

static size_t all_parts(md_part_t part, uint8_t *at)
{
    const md_memory_t was = { md.ram, vdp.vram, md.zram, md.sram };
    uint16_t *const rom = md.rom;
    state_at = at;
    state_size = 0;
    part(was.ram, 0x10000);
    part(was.vram, 0x10000);
    part(was.zram, 0x2000);
    part(&md, offsetof(md_t, frame));
    part(&vdp, sizeof vdp);
    zbus_state(part);
    eeprom_state(part);
    sound_state(part);
    // Where things are is not part of it
    vdp.vram = was.vram;
    md.ram = was.ram;
    md.rom = rom;
    md.zram = was.zram;
    md.sram = was.sram;
    return state_size;
}

size_t md_state_save(uint8_t *to) { return all_parts(to ? part_save : part_size, to); }

size_t md_state_load(const uint8_t *from)
{
    const size_t n = all_parts(from ? part_load : part_size, (uint8_t *)from);
    if (from) map_all();
    return n;
}

// May run at the same time as md_state_save on the other core
static uint8_t *sound_at;
static size_t sound_size;
static void sound_part_size(void *p, size_t n) { (void)p; sound_size += n; }
static void sound_part_save(void *p, size_t n) { memcpy(sound_at + sound_size, p, n); sound_size += n; }
static void sound_part_load(void *p, size_t n) { memcpy(p, sound_at + sound_size, n); sound_size += n; }

static size_t sound_parts(md_part_t part, uint8_t *at)
{
    sound_at = at;
    sound_size = 0;
    sound_chips_state(part);
    return sound_size;
}

size_t md_sound_state_save(uint8_t *to) { return sound_parts(to ? sound_part_save : sound_part_size, to); }
size_t md_sound_state_load(const uint8_t *from) { return sound_parts(from ? sound_part_load : sound_part_size, (uint8_t *)from); }
