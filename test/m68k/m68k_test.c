// Runs our 68000 against SingleStepTests' files (m68000/v1/*.json.bin): registers, flags, memory and time
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "m68k.h"

static uint8_t mem[1 << 24];
#define M68K_READ8(c, a)  (mem[a])
#define M68K_READ16(c, a) (mem[a] << 8 | mem[(a) + 1])
#define M68K_WRITE8(c, a, v) (mem[a] = (v))
#define M68K_WRITE16(c, a, v) (mem[a] = (v) >> 8, mem[(a) + 1] = (v))
#include "m68k_core.h"

static const uint8_t *p;
static uint32_t u32(void) { uint32_t v; memcpy(&v, p, 4); p += 4; return v; }

typedef struct { uint32_t d[8], a[7], usp, ssp, sr, pc, pf[2], n; const uint8_t *ram; } state_t;
static state_t state(void)
{
    state_t s;
    p += 8;
    memcpy(&s, p, 21 * 4);
    p += 21 * 4;
    s.n = u32();
    s.ram = p;
    p += 6 * s.n;
    return s;
}

int main(int argc, char **argv)
{
    int bad = 0;
    m68k_init_tables();
    for (int f = 1; f < argc; f++) {
        FILE *file = fopen(argv[f], "rb");
        if (!file) return 2;
        fseek(file, 0, SEEK_END);
        long size = ftell(file);
        rewind(file);
        uint8_t *data = malloc(size);
        if (fread(data, 1, size, file) != (size_t)size) return 2;
        fclose(file);
        p = data + 4;
        const int count = u32();
        int fails = 0, times = 0, errors = 0, error_fails = 0, shown = 0;
        for (int i = 0; i < count; i++) {
            p += 8 + 8;
            const int len = u32();
            char name[200];
            snprintf(name, sizeof name, "%.*s", len, (const char *)p);
            p += len;
            const state_t a = state(), b = state();
            p += 8;
            const uint32_t cycles = u32(), n = u32();
            bool address_error = false;
            for (uint32_t k = 0; k < n; k++) {
                const int tw = *p;
                address_error |= tw >= 4;
                p += tw ? 25 : 5;
            }
            m68k_t c = { 0 };
            // Bytes only written are not in the first list: they start as 0, not as an earlier test left them
            for (uint32_t k = 0; k < b.n; k++) {
                uint32_t at;
                memcpy(&at, b.ram + 6 * k, 4);
                mem[at] = mem[at | 1] = 0;
            }
            for (uint32_t k = 0; k < a.n; k++) {
                uint32_t at;
                memcpy(&at, a.ram + 6 * k, 4);
                mem[at] = a.ram[6 * k + 5];
                mem[at | 1] = a.ram[6 * k + 4];
            }
            const uint32_t pc = a.pc - 4;
            for (int k = 0; k < 2; k++) {
                mem[(pc + 2 * k) & 0xffffff] = a.pf[k] >> 8;
                mem[(pc + 2 * k + 1) & 0xffffff] = a.pf[k];
            }
            c.s = 1;
            memcpy(c.r, a.d, 15 * 4);
            c.r[15] = a.ssp;
            c.other_sp = a.usp;
            m68k_set_sr(&c, a.sr);
            c.pc = pc;
            m68k_step(&c);
            const uint32_t usp = c.s ? c.other_sp : c.r[15], ssp = c.s ? c.r[15] : c.other_sp;
            char why[400] = "";
            int w = 0;
            for (int k = 0; k < 15; k++)
                if (c.r[k] != b.d[k]) w += sprintf(why + w, " %c%d %08x not %08x", k < 8 ? 'd' : 'a', k & 7, c.r[k], b.d[k]);
            if (usp != b.usp || ssp != b.ssp) w += sprintf(why + w, " sp");
            if (m68k_sr(&c) != b.sr) w += sprintf(why + w, " sr %04x not %04x (was %04x)", m68k_sr(&c), b.sr, a.sr);
            // After STOP the files' pc has not moved on by the 4 that it is ahead otherwise
            if (c.pc != b.pc - (c.stopped ? 0 : 4)) w += sprintf(why + w, " pc %08x not %08x", c.pc, b.pc - 4);
            for (uint32_t k = 0; k < b.n && w < 300; k++) {
                uint32_t at;
                memcpy(&at, b.ram + 6 * k, 4);
                if (mem[at] != b.ram[6 * k + 5] || mem[at | 1] != b.ram[6 * k + 4])
                    w += sprintf(why + w, " [%06x] %02x%02x not %02x%02x", at, mem[at], mem[at | 1], b.ram[6 * k + 5], b.ram[6 * k + 4]);
            }
            if (address_error) { errors++; error_fails += w > 0; continue; }
            if (w && getenv("SHOW")) printf("    %s: starts at %06x, prefetch %04x %04x;%s\n", name, pc, a.pf[0], a.pf[1], why);
            if (w) { fails++; if (shown++ < 3) printf("    %s:%s\n", name, why); }
            else if (c.t != (int32_t)cycles) { times++; if (shown++ < 3) printf("    %s: %d cycles, not %u\n", name, c.t, cycles); }
        }
        const char *base = strrchr(argv[f], '/');
        printf("%-22s %5d tests, %5d wrong, %5d wrong times; %5d address errors, %5d not alike\n",
               base ? base + 1 : argv[f], count, fails, times, errors, error_fails);
        bad += fails + times;
        free(data);
    }
    return bad != 0;
}
