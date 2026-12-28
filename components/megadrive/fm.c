// YM2612, our own, after what Yamaha's manuals and people's measurements of the chip say.
// Six channels of four operators, LFO, SSG-EG, DAC. Its timers are in sound.c: the CPUs see those.
// Not done: CSM mode, the test register, the uneven steps around zero of the first Mega Drives' DAC.
#include <math.h>
#include <stdbool.h>
#include <string.h>
#include "chips.h"

enum { ATTACK, DECAY, SUSTAIN, RELEASE };
enum { MAX_ATT = 0x3ff };

typedef struct {
    // as written
    uint8_t dt, mul, ks, ar, dr, sr, rr, sl, ssg;
    bool am;
    uint16_t tl;
    // worked out from that and the frequency
    uint32_t step;
    uint8_t rate[4];
    uint16_t sustain;
    // running
    uint32_t phase;
    uint16_t att;
    uint8_t state;
    bool key, inverted;
} op_t;

typedef struct {
    op_t op[4];                 // in the order S1, S2, S3, S4
    uint16_t fnum;
    uint8_t block, latch;       // latch: the upper byte waits for the lower one
    uint8_t alg, fb, ams, pms;
    int32_t left, right;        // masks
    int32_t back[2];            // S1's last two outputs
    bool dirty;                 // step and rate need working out
} channel_t;

static struct {
    channel_t ch[6];
    uint16_t fnum3[3];          // channel 3's operators S1, S2, S3 when each has its own
    uint8_t block3[3], latch3;
    bool special;
    uint8_t lfo_rate, lfo;
    bool lfo_on;
    int lfo_count;
    uint32_t eg_count;
    int eg_part;
    bool dac_on;
    int32_t dac;
} f;

static uint16_t log_sine[256], power[256];

static const uint8_t detune[4][32] = {
    { 0 },
    { 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 3, 3, 3, 4, 4, 4, 5, 5, 6, 6, 7, 8, 8, 8, 8 },
    { 1, 1, 1, 1, 2, 2, 2, 2, 2, 3, 3, 3, 4, 4, 4, 5, 5, 6, 6, 7, 8, 8, 9, 10, 11, 12, 13, 14, 16, 16, 16, 16 },
    { 2, 2, 2, 2, 2, 3, 3, 3, 4, 4, 4, 5, 5, 6, 6, 7, 8, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 20, 22, 22, 22, 22 },
};

void fm_init(void)
{
    for (int i = 0; i < 256; i++) {
        log_sine[i] = lround(-log2(sin((i + 0.5) * 3.14159265358979 / 512)) * 256);
        power[i] = lround(exp2(-(i + 1) / 256.0) * 2048) << 2;
    }
}

void fm_reset(void)
{
    memset(&f, 0, sizeof f);
    for (int c = 0; c < 6; c++) {
        f.ch[c].left = f.ch[c].right = -1;
        f.ch[c].dirty = true;
        for (int o = 0; o < 4; o++) { f.ch[c].op[o].att = MAX_ATT; f.ch[c].op[o].state = RELEASE; }
    }
}

// ---- Frequencies and rates

static uint32_t key_code(uint32_t fnum, uint32_t block)
{
    const uint32_t f11 = fnum >> 10 & 1, f10 = fnum >> 9 & 1, f9 = fnum >> 8 & 1, f8 = fnum >> 7 & 1;
    return block << 2 | f11 << 1 | (f11 ? f10 | f9 | f8 : f10 & f9 & f8);
}

static uint32_t phase_step(const op_t *o, uint32_t fnum2, uint32_t fnum, uint32_t block)  // fnum2: fnum * 2 with vibrato
{
    uint32_t s = (fnum2 << block) >> 2;
    const uint32_t d = detune[o->dt & 3][key_code(fnum, block)];
    s = (o->dt & 4 ? s - d : s + d) & 0x1ffff;
    return o->mul ? s * o->mul : s >> 1;
}

static void op_frequency(int c, int i, uint32_t *fnum, uint32_t *block)
{
    if (c == 2 && f.special && i < 3) { *fnum = f.fnum3[i]; *block = f.block3[i]; }
    else { *fnum = f.ch[c].fnum; *block = f.ch[c].block; }
}

static void work_out(int c)
{
    channel_t *ch = &f.ch[c];
    ch->dirty = false;
    for (int i = 0; i < 4; i++) {
        op_t *o = &ch->op[i];
        uint32_t fnum, block;
        op_frequency(c, i, &fnum, &block);
        o->step = phase_step(o, fnum * 2, fnum, block);
        const int extra = key_code(fnum, block) >> (3 - o->ks);
        const uint8_t r[4] = { o->ar, o->dr, o->sr, o->rr * 2 + 1 };
        for (int k = 0; k < 4; k++) {
            const int v = r[k] ? 2 * r[k] + extra : 0;
            o->rate[k] = v > 63 ? 63 : v;
        }
        o->sustain = o->sl == 15 ? 0x3e0 : o->sl << 5;
    }
}

// ---- Envelopes: a step every third sample

static int eg_increment(int rate)
{
    // Which of 8 steps count; and at the quick rates, which count double
    static const uint8_t slow[4] = { 0xaa, 0xba, 0xee, 0xfe }, fast[4] = { 0, 0x88, 0xaa, 0xee };
    if (rate < 2) return 0;
    if (rate < 48) {
        const int shift = 11 - (rate >> 2);
        if (f.eg_count & ((1 << shift) - 1)) return 0;
        const int at = f.eg_count >> shift & 7;
        return (rate < 4 ? 0xaa : slow[rate & 3]) >> at & 1;
    }
    if (rate >= 60) return 8;
    const int at = f.eg_count & 7;
    return 1 << ((rate >> 2) - 12) << (fast[rate & 3] >> at & 1);
}

static void start(op_t *o)
{
    o->state = ATTACK;
    if (o->rate[ATTACK] >= 62) o->att = 0;
}

static void key(int c, int i, bool on)
{
    op_t *o = &f.ch[c].op[i];
    if (on == o->key) return;
    o->key = on;
    if (on) {
        if (f.ch[c].dirty) work_out(c);
        o->phase = 0;
        o->inverted = o->ssg & 8 && o->ssg & 4;
        start(o);
    } else {
        if (o->state != RELEASE && o->ssg & 8 && o->inverted) o->att = (0x200 - o->att) & MAX_ATT;
        o->inverted = false;
        o->state = RELEASE;
    }
}

static void eg_step(op_t *o)
{
    if (o->state == RELEASE && o->att == MAX_ATT) return;
    if (o->state == ATTACK && o->att == 0) o->state = DECAY;
    if (o->state == DECAY && o->att >= o->sustain) o->state = SUSTAIN;
    const int rate = o->rate[o->state], inc = eg_increment(rate);
    if (!inc) return;
    int att = o->att;
    if (o->state == ATTACK) {
        if (rate < 62) att += (~att * inc) >> 4;    // so quick only counts at the key
    } else if (!(o->ssg & 8)) {
        att += inc;
    } else if (att < 0x200) {
        att += 4 * inc;
    }
    o->att = att > MAX_ATT ? MAX_ATT : att;
}

// SSG-EG: at half way down the envelope starts again, turns round, or stays
static void ssg_step(op_t *o)
{
    if (!(o->ssg & 8)) { o->inverted = false; return; }
    if (o->att < 0x200) return;
    if (o->ssg & 1) {                               // hold
        o->inverted = (o->ssg >> 2 & 1) ^ (o->ssg >> 1 & 1);
        if (o->state != ATTACK) o->att = o->inverted ? 0x200 : MAX_ATT;
    } else {
        if (o->ssg & 2) o->inverted = !o->inverted; else o->phase = 0;
        if (o->state == DECAY || o->state == SUSTAIN) start(o);
    }
    if (o->state == RELEASE) o->att = MAX_ATT;
}

// ---- Registers

static void set_key(uint8_t v)
{
    int c = v & 3;
    if (c == 3) return;
    if (v & 4) c += 3;
    for (int i = 0; i < 4; i++) key(c, i, v >> (4 + i) & 1);
}

void fm_write(int part, int r, uint8_t v)
{
    if (r < 0x30) {
        if (part) return;
        switch (r) {
        case 0x22: f.lfo_on = v & 8; f.lfo_rate = v & 7; if (!f.lfo_on) f.lfo = f.lfo_count = 0; break;
        case 0x27: if (f.special != !!(v & 0xc0)) { f.special = v & 0xc0; f.ch[2].dirty = true; } break;
        case 0x28: set_key(v); break;
        case 0x2a: f.dac = ((int)v - 128) << 6; break;
        case 0x2b: f.dac_on = v & 0x80; break;
        }
        return;
    }
    if ((r & 3) == 3 || r >= 0xb8) return;
    const int c = (r & 3) + 3 * part;
    channel_t *ch = &f.ch[c];
    if (r < 0xa0) {
        static const uint8_t order[4] = { 0, 2, 1, 3 };
        op_t *o = &ch->op[order[r >> 2 & 3]];
        switch (r >> 4) {
        case 3: o->dt = v >> 4 & 7; o->mul = v & 15; break;
        case 4: o->tl = (v & 0x7f) << 3; return;
        case 5: o->ks = v >> 6; o->ar = v & 31; break;
        case 6: o->am = v & 0x80; o->dr = v & 31; break;
        case 7: o->sr = v & 31; break;
        case 8: o->sl = v >> 4; o->rr = v & 15; break;
        case 9: o->ssg = v & 15; return;
        }
        ch->dirty = true;
        return;
    }
    switch (r & 0xfc) {
    case 0xa0:
        ch->fnum = (ch->latch & 7) << 8 | v;
        ch->block = ch->latch >> 3 & 7;
        ch->dirty = true;
        break;
    case 0xa4: ch->latch = v; break;
    case 0xa8: {
        if (part) return;
        const int i = (r & 3) == 0 ? 2 : (r & 3) - 1;       // A8: S3, A9: S1, AA: S2
        f.fnum3[i] = (f.latch3 & 7) << 8 | v;
        f.block3[i] = f.latch3 >> 3 & 7;
        f.ch[2].dirty = true;
        break;
    }
    case 0xac: if (!part) f.latch3 = v; break;
    case 0xb0: ch->alg = v & 7; ch->fb = v >> 3 & 7; break;
    case 0xb4:
        ch->left = v & 0x80 ? -1 : 0;
        ch->right = v & 0x40 ? -1 : 0;
        ch->ams = v >> 4 & 3;
        ch->pms = v & 7;
        break;
    }
}

// ---- Samples

static inline int32_t wave(uint32_t phase, uint32_t att)    // 10 bits of each: 14 bits, signed
{
    const uint32_t i = phase & 0x100 ? ~phase & 0xff : phase & 0xff;
    const uint32_t l = log_sine[i] + (att << 2);
    const int32_t v = l < 0x1a00 ? power[l & 0xff] >> (l >> 8) : 0;
    return phase & 0x200 ? -v : v;
}

static inline uint32_t loudness(const op_t *o, uint32_t am)
{
    uint32_t a = o->att;
    if (o->inverted) a = (0x200 - a) & MAX_ATT;
    a += o->tl + (o->am ? am : 0);
    return a > MAX_ATT ? MAX_ATT : a;
}

static bool silent(const channel_t *ch)
{
    // Only the operators that are heard count: after a key on everything starts from phase 0
    static const uint8_t heard[8] = { 8, 8, 8, 8, 10, 14, 14, 15 };
    for (int i = 0; i < 4; i++)
        if (heard[ch->alg] >> i & 1 && !(ch->op[i].state == RELEASE && ch->op[i].att == MAX_ATT)) return false;
    return true;
}

static void vibrato(int c, uint32_t steps[4])
{
    // Of 1024ths of the frequency number, by depth, over a quarter of the wave
    static const uint8_t depth[8][8] = {
        { 0 }, { 0, 0, 0, 0, 4, 4, 4, 4 }, { 0, 0, 0, 4, 4, 4, 8, 8 }, { 0, 0, 4, 4, 8, 8, 12, 12 },
        { 0, 0, 4, 8, 8, 8, 12, 16 }, { 0, 0, 8, 12, 16, 16, 20, 24 }, { 0, 0, 16, 24, 32, 32, 40, 48 },
        { 0, 0, 32, 48, 64, 64, 80, 96 } };
    const channel_t *ch = &f.ch[c];
    const int at = f.lfo >> 2, q = at & 8 ? 7 - (at & 7) : at & 7;
    for (int i = 0; i < 4; i++) {
        uint32_t fnum, block;
        op_frequency(c, i, &fnum, &block);
        const int d = fnum * depth[ch->pms][q] >> 10;
        steps[i] = phase_step(&ch->op[i], (fnum * 2 + (at & 16 ? -d : d)) & 0xfff, fnum, block);
    }
}

static int32_t channel(int c)
{
    channel_t *ch = &f.ch[c];
    op_t *o = ch->op;
    uint32_t am = 0;
    if (f.lfo_on && ch->ams) {
        static const uint8_t shift[4] = { 8, 3, 1, 0 };
        am = (uint32_t)((f.lfo < 64 ? 63 - f.lfo : f.lfo - 64) * 2) >> shift[ch->ams];
    }
    if (f.lfo_on && ch->pms) {
        uint32_t steps[4];
        vibrato(c, steps);
        for (int i = 0; i < 4; i++) o[i].phase += steps[i];
    } else {
        for (int i = 0; i < 4; i++) o[i].phase += o[i].step;
    }
#define OP(i, mod) wave((o[i].phase >> 10) + ((mod) >> 1), loudness(&o[i], am))
    const int32_t fb = ch->fb ? (ch->back[0] + ch->back[1]) >> (10 - ch->fb) : 0;
    const int32_t s1 = wave((o[0].phase >> 10) + fb, loudness(&o[0], am));
    ch->back[1] = ch->back[0];
    ch->back[0] = s1;
    int32_t out;
#define CUT(v) ((v) & ~31)          // its DAC has 9 bits: each operator that is heard is cut to that
    switch (ch->alg) {
    case 0: out = CUT(OP(3, OP(2, OP(1, s1)))); break;
    case 1: out = CUT(OP(3, OP(2, s1 + OP(1, 0)))); break;
    case 2: out = CUT(OP(3, s1 + OP(2, OP(1, 0)))); break;
    case 3: out = CUT(OP(3, OP(1, s1) + OP(2, 0))); break;
    case 4: out = CUT(OP(1, s1)) + CUT(OP(3, OP(2, 0))); break;
    case 5: out = CUT(OP(1, s1)) + CUT(OP(2, s1)) + CUT(OP(3, s1)); break;
    case 6: out = CUT(OP(1, s1)) + CUT(OP(2, 0)) + CUT(OP(3, 0)); break;
    default: out = CUT(s1) + CUT(OP(1, 0)) + CUT(OP(2, 0)) + CUT(OP(3, 0)); break;
    }
    if (out > 8160) out = 8160;
    if (out < -8192) out = -8192;
    return out;
}

void fm_run(int32_t *out, int n)
{
    static const uint8_t lfo_period[8] = { 108, 77, 71, 67, 62, 44, 8, 5 };
    bool on[6];
    for (int c = 0; c < 6; c++) {
        if (f.ch[c].dirty) work_out(c);
        on[c] = !silent(&f.ch[c]) && !(c == 5 && f.dac_on);
    }
    for (; n; n--, out += 2) {
        if (f.lfo_on && ++f.lfo_count >= lfo_period[f.lfo_rate]) {
            f.lfo_count = 0;
            f.lfo = (f.lfo + 1) & 127;
        }
        const bool eg = ++f.eg_part == 3;
        if (eg) { f.eg_part = 0; f.eg_count++; }
        for (int c = 0; c < 6; c++) {
            channel_t *ch = &f.ch[c];
            if (on[c]) for (int i = 0; i < 4; i++) ssg_step(&ch->op[i]);
            if (eg) for (int i = 0; i < 4; i++) eg_step(&ch->op[i]);
            if (on[c]) {
                const int32_t v = channel(c);
                out[0] += v & ch->left;
                out[1] += v & ch->right;
            }
        }
        if (f.dac_on) {
            out[0] += f.dac & f.ch[5].left;
            out[1] += f.dac & f.ch[5].right;
        }
    }
}

void fm_state(void (*part)(void *p, size_t n)) { part(&f, sizeof f); }
