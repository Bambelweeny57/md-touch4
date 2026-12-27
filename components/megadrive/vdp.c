// The VDP: registers, memory, DMA, and the picture line by line
#include <string.h>
#include "md.h"

vdp_t vdp MD_HOT;

#define R vdp.reg
#define H40 (R[12] & 1)
#define INTERLACE2 ((R[12] & 6) == 6)

static uint16_t spread[2][256] MD_HOT;  // the two pixels in a byte, as bytes; [1] the other way round

// ---- Interrupts

void vdp_update_irq(void)
{
    md.cpu.irq = vdp.vint_due && R[1] & 0x20 ? 6 : vdp.hint_due && R[0] & 0x10 ? 4 : 0;
}

void vdp_iack(int level)
{
    // It clears the higher one, whichever the CPU took: Fatal Rewind lives by that
    if (level == 6 || (vdp.vint_due && R[1] & 0x20)) vdp.vint_due = false; else vdp.hint_due = false;
    vdp_update_irq();
}

// ---- Memory

static void set_colour(int i, uint32_t v)
{
    // What the chip's DAC gives, in 15 steps: a normal colour uses every second one
    static const uint8_t level[15] = { 0, 29, 52, 70, 87, 101, 116, 130, 144, 158, 172, 187, 206, 228, 255 };
    const int r = v >> 1 & 7, g = v >> 5 & 7, b = v >> 9 & 7;
    vdp.cram[i] = v & 0xeee;
    for (int k = 0; k < 3; k++) {
        const int R8 = level[k == 0 ? r : k == 1 ? 2 * r : r + 7], G8 = level[k == 0 ? g : k == 1 ? 2 * g : g + 7],
                  B8 = level[k == 0 ? b : k == 1 ? 2 * b : b + 7];
        vdp.colours[k][i] = (R8 >> 3) << 11 | (G8 >> 2) << 5 | B8 >> 3;
    }
}

static inline void put(uint32_t v)      // a word, to where the code says
{
    const uint32_t a = vdp.addr;
    switch (vdp.code & 15) {
    case 1: vdp.vram[(a & 0xffff) >> 1] = a & 1 ? (uint16_t)(v << 8 | v >> 8) : v; break;
    case 3: set_colour(a >> 1 & 63, v); break;
    case 5: if ((a >> 1 & 63) < 40) vdp.vsram[a >> 1 & 63] = v & 0x7ff; break;
    }
    vdp.addr += R[15];
}

uint32_t vdp_read_data(void)
{
    const uint32_t a = vdp.addr;
    uint32_t v = 0;
    vdp.pending = false;
    switch (vdp.code & 15) {
    case 0: v = vdp.vram[(a & 0xffff) >> 1]; break;
    case 4: v = (a >> 1 & 63) < 40 ? vdp.vsram[a >> 1 & 63] : 0; break;
    case 8: v = vdp.cram[a >> 1 & 63]; break;
    }
    vdp.addr += R[15];
    return v;
}

// ---- DMA

static inline bool blanked(int line) { return !(R[1] & 0x40) || line >= md.height; }

// How long the VDP takes for n transfers from time t on: it gets fewer slots while it draws
static int32_t dma_time(int32_t t, uint32_t n, int per_line_active, int per_line_blank)
{
    int32_t took = 0;
    while (n) {
        const int line = (t + took) * 7 / 3420 % md.lines;
        const int rate = blanked(line) ? per_line_blank : per_line_active;
        if (n <= (uint32_t)rate) { took += (int32_t)n * 489 / rate; break; }
        n -= rate;
        took += 489;
    }
    return took;
}

static void dma_copy_from_68k(void)
{
    uint32_t n = R[19] | R[20] << 8;
    uint32_t from = (R[21] | R[22] << 8 | (R[23] & 0x7f) << 16) << 1;
    if (!n) n = 0x10000;
    const bool to_vram = (vdp.code & 15) == 1;
    const int h40 = H40;
    md.cpu.t += to_vram ? dma_time(md.cpu.t, n, h40 ? 9 : 8, h40 ? 102 : 83) : dma_time(md.cpu.t, n, h40 ? 18 : 16, h40 ? 205 : 167);
    for (uint32_t i = 0; i < n; i++) {
        const uint16_t *p = md.rmap[from >> 16];
        put(p ? p[(from & 0xffff) >> 1] : md_read16(from));
        from = (from & 0xfe0000) | ((from + 2) & 0x1ffff);      // stays in its 128 KB
    }
    R[19] = R[20] = 0;
    R[21] = from >> 1;
    R[22] = from >> 9;
}

static void dma_fill(uint32_t v)
{
    uint32_t n = R[19] | R[20] << 8;
    if (!n) n = 0x10000;
    vdp.busy_until = md.cpu.t + dma_time(md.cpu.t, n, H40 ? 18 : 16, H40 ? 204 : 166);
    if ((vdp.code & 15) == 1) {
        uint8_t *vram = (uint8_t *)vdp.vram;
        uint32_t a = vdp.addr;
        const uint8_t b = v >> 8;
        for (; n; n--) {
            vram[(a & 0xffff) ^ 1 ^ 1] = b;     // it writes the other byte of the word
            a += R[15];
        }
        vdp.addr = a;
    } else {
        for (; n; n--) put(v);
    }
    R[19] = R[20] = 0;
}

static void dma_copy(void)
{
    uint32_t n = R[19] | R[20] << 8, from = R[21] | R[22] << 8;
    if (!n) n = 0x10000;
    vdp.busy_until = md.cpu.t + dma_time(md.cpu.t, n, H40 ? 9 : 8, H40 ? 102 : 83);
    uint8_t *vram = (uint8_t *)vdp.vram;
    for (; n; n--) {
        vram[(vdp.addr & 0xffff) ^ 1] = vram[(from & 0xffff) ^ 1];
        from++;
        vdp.addr += R[15];
    }
    R[19] = R[20] = 0;
    R[21] = from;
    R[22] = from >> 8;
}

// Four words can wait for their turn; with more the CPU waits. The VDP takes few while it draws
static void fifo(void)
{
    const int32_t now = md.cpu.t;
    const bool vram = (vdp.code & 15) == 1;
    const int each = blanked(vdp.line) ? (vram ? 5 : 3) : H40 ? (vram ? 54 : 27) : (vram ? 61 : 31);
    vdp.fifo_until = (vdp.fifo_until > now ? vdp.fifo_until : now) + each;
    vdp.fifo_each = each;
    if (vdp.fifo_until > now + 4 * each) md.cpu.t = vdp.fifo_until - 4 * each;
}

void vdp_write_data(uint32_t v)
{
    vdp.pending = false;
    fifo();
    put(v);
    if (vdp.fill) {
        vdp.fill = false;
        dma_fill(v);
    }
}

// ---- Commands and status

void vdp_write_control(uint32_t v)
{
    if (!vdp.pending) {
        if ((v & 0xc000) == 0x8000) {
            const int r = v >> 8 & 31;
            if (r < 24 && (R[1] & 4 || r <= 10)) R[r] = v;
            if (r == 0 || r == 1) {
                const int was = md.cpu.irq;
                vdp_update_irq();
                if (md.cpu.irq > was) md.cpu.irq_late = md.cpu.irq;
            }
            vdp.code = (vdp.code & 0x3c) | 2;
            return;
        }
        vdp.pending = true;
        vdp.addr = (vdp.addr & 0xc000) | (v & 0x3fff);
        vdp.code = (vdp.code & 0x3c) | v >> 14;
        return;
    }
    vdp.pending = false;
    vdp.addr = (vdp.addr & 0x3fff) | (v & 3) << 14;
    vdp.code = (vdp.code & 3) | (v >> 2 & 0x3c);
    if (!(vdp.code & 0x20) || !(R[1] & 0x10)) return;
    vdp.code &= 0x1f;
    switch (R[23] >> 6) {
    case 2: vdp.fill = true; break;
    case 3: dma_copy(); break;
    default: dma_copy_from_68k(); break;
    }
}

static int hpos(void)       // clocks since the line began
{
    return md.cpu.t - vdp.line * 3420 / 7;
}

uint32_t vdp_read_status(void)
{
    vdp.pending = false;
    const int h = hpos();
    // The CPU can be some way past the end of the line
    const int line = vdp.line + (h >= 489);
    uint32_t v = 0x3400 | vdp.status | md.pal;
    if (vdp.fifo_until <= md.cpu.t) v |= 0x200;
    else if (vdp.fifo_until - md.cpu.t > 3 * vdp.fifo_each) v |= 0x100;
    if (vdp.vint_due) v |= 0x80;
    if (INTERLACE2 && vdp.odd) v |= 0x10;
    if ((line >= md.height && line < md.lines - 1) || !(R[1] & 0x40)) v |= 8;
    if (h % 489 < 110) v |= 4;
    if (md.cpu.t < vdp.busy_until) v |= 2;
    vdp.status = 0;
    return v;
}

uint32_t vdp_read_hv(void)
{
    int h = hpos(), line = vdp.line;
    if (h >= 489) { h -= 489; line++; }
    if (line >= md.lines) line = 0;
    // The V counter skips back, to have all lines in 8 bits
    const int last = md.pal ? md.height == 240 ? 0x10a : 0x102 : 0xea;
    int v = line > last ? line - (md.lines - 256) : line;
    if (INTERLACE2) v = (v << 1 & 0xfe) | (v >> 7 & 1);
    // The H counter: 211 (171) steps in a line, with a jump in the blank part. We begin at the end of the picture
    int c;
    if (H40) { c = 0xa6 + h * 211 / 489; if (c > 0xb6) c += 0xe4 - 0xb7; }
    else { c = 0x86 + h * 171 / 489; if (c > 0x93) c += 0xe9 - 0x94; }
    return (v & 0xff) << 8 | (c & 0xff);
}

// ---- Drawing. Layers are bytes: bit 6 priority, bits 4-5 palette, bits 0-3 colour, 0: see through

#define ALWAYS static inline __attribute__((always_inline))
enum { EDGE = 32 };
static uint32_t line_a[(EDGE + 320 + EDGE) / 4] MD_HOT, line_b[(EDGE + 320 + EDGE) / 4] MD_HOT, line_s[(EDGE + 320 + EDGE) / 4] MD_HOT;

// Eight pixels of a tile's row. to need not be aligned
ALWAYS void tile(uint8_t *to, uint32_t name, uint32_t row, uint32_t at_shift)
{
    // at_shift: 5, or 6 for tiles of 8 x 16
    const uint32_t lines = at_shift == 5 ? 7 : 15;
    if (name & 0x1000) row ^= lines;
    const uint16_t *p = vdp.vram + (((name & 0x7ff) << at_shift & 0xffff) >> 1) + 2 * row;
    const uint32_t look = (name >> 9 & 0x70) * 0x0101;
    const uint32_t w0 = p[0], w1 = p[1];
    uint32_t px[2];
    if (!(w0 | w1)) {
        px[0] = px[1] = look * 0x10001;
    } else if (name & 0x800) {
        const uint16_t *s = spread[1];
        px[0] = look * 0x10001 | s[w1 & 0xff] | (uint32_t)s[w1 >> 8] << 16;
        px[1] = look * 0x10001 | s[w0 & 0xff] | (uint32_t)s[w0 >> 8] << 16;
    } else {
        const uint16_t *s = spread[0];
        px[0] = look * 0x10001 | s[w0 >> 8] | (uint32_t)s[w0 & 0xff] << 16;
        px[1] = look * 0x10001 | s[w1 >> 8] | (uint32_t)s[w1 & 0xff] << 16;
    }
    memcpy(to, px, 8);
}

ALWAYS void plane_as(uint8_t *out, int line, uint32_t names, uint32_t hscroll, int which, int pairs, bool two)
{
    static const uint8_t sizes[4] = { 32, 64, 32, 128 };
    const uint32_t w = sizes[R[16] & 3], h = sizes[R[16] >> 4 & 3];
    const uint32_t rows = two ? 4 : 3, shift = two ? 6 : 5;
    const uint32_t hmask = (h << rows) - 1;
    const uint32_t y0 = two ? line * 2 + vdp.odd : line;
    const uint32_t sx = -hscroll & (w * 8 - 1);
    const uint32_t part = sx & 15;
    uint32_t col = sx >> 3 & ~1u;
    const bool columns = R[11] & 4;
    uint32_t y = (y0 + vdp.vscroll[which]) & hmask;
    out -= part;
    for (int k = 0; k <= pairs; k++, out += 16, col += 2) {
        if (columns) {
            const int c = part ? k - 1 : k;
            y = (y0 + (c < 0 ? 0 : c < 20 ? vdp.vsram[2 * c + which] : 0)) & hmask;
        }
        const uint32_t at = names + ((y >> rows) * w + (col & (w - 1))) * 2;
        const uint16_t *n = vdp.vram + ((at & 0xffff) >> 1);
        const uint32_t row = y & ((1 << rows) - 1);
        tile(out, n[0], row, shift);
        tile(out + 8, n[1], row, shift);
    }
}

static void plane(uint8_t *out, int line, uint32_t names, uint32_t hscroll, int which, int pairs)
{
    if (INTERLACE2) plane_as(out, line, names, hscroll, which, pairs, true);
    else plane_as(out, line, names, hscroll, which, pairs, false);
}

static void window(uint8_t *out, int line, int from, int to)     // in pairs of tiles
{
    const bool two = INTERLACE2;
    const uint32_t w = H40 ? 64 : 32, names = (R[3] & (H40 ? 0x3c : 0x3e)) << 10;
    const uint32_t row = two ? (line * 2 + vdp.odd) & 15 : line & 7;
    const uint16_t *n = vdp.vram + (((names + (line >> 3) * w * 2) & 0xffff) >> 1);
    for (int i = from * 2; i < to * 2; i++) tile(out + 8 * i, n[i], row, two ? 6 : 5);
}

static void sprites(uint8_t *out, int line)
{
    const int width = H40 ? 320 : 256;
    const int max = H40 ? 80 : 64, max_line = H40 ? 20 : 16;
    const bool two = INTERLACE2;
    const uint16_t *table = vdp.vram + ((R[5] & (H40 ? 0x7e : 0x7f)) << 8);
    const int y0 = two ? line * 2 + vdp.odd + 256 : line + 128;
    const int ymask = two ? 0x3ff : 0x1ff, high = two ? 4 : 3;
    int budget = width, found = 0, link = 0;
    bool masks = false;                 // one with x > 0 has been seen: x = 0 hides the rest
    for (int i = 0; i < max; i++) {
        const uint16_t *s = table + 4 * link;
        const int vsize = (s[1] >> 8 & 3) + 1;
        const int row = y0 - (s[0] & ymask);
        link = s[1] & 0x7f;
        if (row >= 0 && row < vsize << high) {
            if (found++ == max_line) { vdp.status |= 0x40; break; }
            const int hsize = (s[1] >> 10 & 3) + 1;
            const int x = s[3] & 0x1ff;
            if (x) masks = true; else if (masks) break;
            const uint32_t name = s[2];
            const int r = name & 0x1000 ? (vsize << high) - 1 - row : row;
            const uint32_t line_in = r & ((1 << high) - 1), look = name >> 9 & 0x70;
            for (int c = 0; c < hsize && budget > 0; c++, budget -= 8) {
                const int px = x - 128 + 8 * c;
                if (px <= -8 || px >= width) continue;
                const int cell = (name & 0x800 ? hsize - 1 - c : c) * vsize + (r >> high);
                const uint32_t t = (name + cell) & 0x7ff;
                const uint16_t *p = vdp.vram + ((t << (two ? 6 : 5) & 0xffff) >> 1) + 2 * line_in;
                uint32_t bits = (uint32_t)p[0] << 16 | p[1];
                if (!bits) continue;
                uint8_t *to = out + px;
                for (int k = 0; k < 8; k++) {
                    const uint32_t v = name & 0x800 ? bits & 15 : bits >> 28;
                    if (name & 0x800) bits >>= 4; else bits <<= 4;
                    if (!v) continue;
                    if (to[k] & 15) vdp.status |= 0x20;     // two meet
                    else to[k] = look | v;
                }
            }
            if (budget <= 0) break;
        }
        if (!link || link >= max) break;
    }
}

static inline uint32_t full(uint32_t m) { return m << 1 | m | (m - (m >> 6)); }     // from bit 6 of each byte, all 8
static inline uint32_t shows(uint32_t v) { return full(((v & 0x0f0f0f0f) + 0x3f3f3f3f) & 0x40404040); }

static void mix(uint16_t *out, const uint8_t *a, const uint8_t *b, const uint8_t *s, int width)
{
    const uint16_t *colours = vdp.colours[1];
    const uint32_t back4 = (R[7] & 63) * 0x01010101u;
    for (int x = 0; x < width; x += 4) {
        const uint32_t *pa = (const uint32_t *)(a + x), *pb = (const uint32_t *)(b + x), *ps = (const uint32_t *)(s + x);
        const uint32_t A = *pa, B = *pb, S = *ps;
        // Four at once. Full bytes where a layer shows: it has a colour, and is not behind the others
        const uint32_t seen = shows(B);
        uint32_t c = (B & seen) | (back4 & ~seen);
        if (A & 0x0f0f0f0f) {
            const uint32_t m = shows(A) & ~full(~A & c & 0x40404040);
            c = (A & m) | (c & ~m);
        }
        if (S) {
            const uint32_t m = shows(S) & ~full(~S & c & 0x40404040);
            c = (S & m) | (c & ~m);
        }
        out[x] = colours[c & 63];
        out[x + 1] = colours[c >> 8 & 63];
        out[x + 2] = colours[c >> 16 & 63];
        out[x + 3] = colours[c >> 24 & 63];
    }
}

// Shadow and highlight: what has no priority is darker, and sprites in two colours only change brightness
static void mix_shaded(uint16_t *out, const uint8_t *a, const uint8_t *b, const uint8_t *s, int width)
{
    const uint32_t back = R[7] & 63;
    for (int x = 0; x < width; x++) {
        const uint32_t A = a[x], B = b[x], S = s[x];
        uint32_t c = B & 15 ? B : back, light = (A | B) & 0x40 ? 1 : 0;
        if (A & 15 && !(~A & c & 0x40)) c = A;
        if (S && !(~S & c & 0x40)) {
            const uint32_t v = S & 63;
            if (v == 62) light++;
            else if (v == 63) light = 0;
            else {
                c = S;
                if (S & 0x40 || (v & 15) == 14) light = 1;
            }
        }
        out[x] = vdp.colours[light][c & 63];
    }
}

void vdp_draw_line(int line, uint16_t *out)
{
    const bool h40 = H40;
    const int width = h40 ? 320 : 256, pairs = width / 16;
    if (!(R[1] & 0x40)) {
        const uint16_t c = vdp.colours[1][R[7] & 63];
        for (int x = 0; x < width; x++) out[x] = c;
        return;
    }
    uint8_t *a = (uint8_t *)line_a + EDGE, *b = (uint8_t *)line_b + EDGE, *s = (uint8_t *)line_s + EDGE;

    static const uint8_t scroll_mask[4] = { 0, 7, 0xf8, 0xff };     // whole, (by 8 lines), tiles, lines
    const uint32_t table = (R[13] & 0x3f) << 10;
    const uint16_t *scroll = vdp.vram + ((table + (line & scroll_mask[R[11] & 3]) * 4) >> 1);
    plane(b, line, (R[4] & 7) << 13, scroll[1] & 0x3ff, 1, pairs);

    // The window takes the place of plane A
    const int split = R[17] & 31, vsplit = (R[18] & 31) * 8;
    int from = 0, to = 0;
    if (R[18] & 0x80 ? line >= vsplit : line < vsplit) to = pairs;
    else if (R[17] & 0x80) { from = split < pairs ? split : pairs; to = pairs; }
    else to = split < pairs ? split : pairs;
    if (to - from < pairs) plane(a, line, (R[2] & 0x38) << 10, scroll[0] & 0x3ff, 0, pairs);
    if (to > from) window(a, line, from, to);

    memset(line_s, 0, sizeof line_s);
    sprites(s, line);

    if (R[12] & 8) mix_shaded(out, a, b, s, width); else mix(out, a, b, s, width);
    if (R[0] & 0x20) {                          // the left 8 pixels blank
        const uint16_t c = vdp.colours[1][R[7] & 63];
        for (int x = 0; x < 8; x++) out[x] = c;
    }
}

void vdp_init(void)
{
    for (int i = 0; i < 256; i++) {
        spread[0][i] = i >> 4 | (i & 15) << 8;
        spread[1][i] = (i & 15) | (i >> 4) << 8;
    }
}

void vdp_reset(void)
{
    uint16_t *vram = vdp.vram;
    memset(&vdp, 0, sizeof vdp);
    vdp.vram = vram;
    R[12] = 0x81;
    R[15] = 2;
    for (int i = 0; i < 64; i++) set_colour(i, 0);
}
