// SN76489 as in the VDP: three tones and noise
#include "chips.h"

static struct {
    uint16_t tone[3];           // as written
    uint16_t period[4], count[4];
    uint8_t volume[4], high[4];
    uint8_t latch, noise;
    uint16_t shift;
    int32_t dc;
    uint32_t part;              // of a tick, left from the sample before
} p;

static const int16_t level[16] = {      // 2 dB a step
    2800, 2224, 1767, 1403, 1115, 886, 703, 559, 444, 353, 280, 222, 177, 140, 111, 0 };

void psg_reset(void)
{
    p = (typeof(p)){ 0 };
    for (int i = 0; i < 4; i++) { p.volume[i] = 15; p.period[i] = p.count[i] = 1; }
    p.shift = 0x8000;
}

static void noise_period(void)
{
    const int n = p.noise & 3;
    p.period[3] = n == 3 ? p.period[2] : 16 << n;
}

void psg_write(uint8_t v)
{
    if (v & 0x80) p.latch = v >> 4 & 7;
    const int c = p.latch >> 1;
    if (p.latch & 1) { p.volume[c] = v & 15; return; }
    if (c == 3) {
        p.noise = v & 7;
        p.shift = 0x8000;
    } else {
        p.tone[c] = v & 0x80 ? (p.tone[c] & 0x3f0) | (v & 15) : (p.tone[c] & 15) | (v & 0x3f) << 4;
        p.period[c] = p.tone[c] ? p.tone[c] : 1;
    }
    noise_period();
}

void psg_run(int32_t *out, int n)
{
    if (p.volume[0] == 15 && p.volume[1] == 15 && p.volume[2] == 15 && p.volume[3] == 15 && p.dc == 0) return;
    for (int i = 0; i < n; i++, out += 2) {
        p.part += 144 * 7;              // one tick is 16 clocks of the Z80, that is 240 / 7 of the 68000
        const int ticks = p.part / 240;
        p.part %= 240;
        int32_t sum = 0;
        for (int c = 0; c < 4; c++) {
            const int32_t v = level[p.volume[c]];
            int high = 0;               // ticks for which it was
            for (int left = ticks; left;) {
                const int step = left < p.count[c] ? left : p.count[c];
                if (c < 3 ? p.high[c] : p.shift & 1) high += step;
                left -= step;
                p.count[c] -= step;
                if (p.count[c]) continue;
                p.count[c] = p.period[c];
                p.high[c] ^= 1;
                if (c == 3 && p.high[3]) {
                    const uint32_t s = p.shift;
                    p.shift = s >> 1 | ((p.noise & 4 ? (s ^ s >> 3) & 1 : s & 1) << 15);
                }
            }
            sum += v * high;
        }
        sum = sum * 16 / ticks;
        p.dc += (sum - p.dc) >> 10;     // it only goes up from 0: take the middle away
        if (sum == 0 && p.dc < 1024 && p.dc > -1024) p.dc = 0;
        const int32_t v = (sum - p.dc) >> 4;
        out[0] += v;
        out[1] += v;
    }
}

void psg_state(void (*part)(void *p, size_t n)) { part(&p, sizeof p); }
