// Between the CPUs and the sound chips. What is written is only noted down with its time, and played at
// the end of the frame: sound_play can then be another core's work. What the CPUs can read, the FM
// chip's timers, is worked out here at once.
#include <string.h>
#include "chips.h"
#include "md.h"

enum { LOG = 8192, CLOCKS = 144, BEFORE = 2 };
typedef struct { uint16_t at; uint8_t what, reg, value; } event_t;     // at: sample; what: 0, 1 FM parts, 2 PSG, 3 FM reset

static event_t logs[2][LOG];
static event_t *events = logs[0];
static int count;
static int32_t rest;            // clocks of the frame before that made no whole sample

static struct {
    uint8_t reg[2];
    uint16_t a;
    uint8_t b, control, flags;
    int32_t start_a, start_b;   // sample at which each began its round; samples since the frame's start
} timer;

static double step = 53267.0 / 48000;
static double position;         // of the next sample for the DAC, from the first of those kept
static int32_t last[2 * BEFORE];    // the samples before the first: one for the DAC can begin in the frame before
static void (*wait_player)(void), (*start_player)(void);

int md_sound_rate_set(double fps, int rate)
{
    // The samples of one emulated frame have to fill exactly one shown frame
    step = md.frame_t / (double)CLOCKS * fps / rate;
    return (int)(rate / fps) + 1;
}

void sound_init(void) { fm_init(); }

void sound_reset(void)
{
    fm_reset();
    psg_reset();
    memset(&timer, 0, sizeof timer);
    count = 0;
    rest = 0;
    position = 0;
    memset(last, 0, sizeof last);
}

static int32_t sample_at(int32_t t) { return t < 0 ? 0 : (t + rest) / CLOCKS; }

static void note(int32_t t, int what, int reg, uint32_t v)
{
    if (count == LOG) return;
    int at = sample_at(t);
    if (count && at < events[count - 1].at) at = events[count - 1].at;      // the CPUs take turns: keep the order
    events[count++] = (event_t){ at, what, reg, v };
}

static void timers_to(int32_t now)
{
    const int32_t pa = 1024 - timer.a, pb = (256 - timer.b) * 16;
    if (timer.control & 1 && now - timer.start_a >= pa) {
        timer.start_a += (now - timer.start_a) / pa * pa;
        if (timer.control & 4) timer.flags |= 1;
    }
    if (timer.control & 2 && now - timer.start_b >= pb) {
        timer.start_b += (now - timer.start_b) / pb * pb;
        if (timer.control & 8) timer.flags |= 2;
    }
}

void sound_fm_write(int32_t t, int port, uint32_t v)
{
    const int part = port >> 1;
    if (!(port & 1)) {
        // One address register for both halves: a write to either forgets the other's
        timer.reg[0] = v;
        timer.reg[1] = part;
        return;
    }
    const int reg = timer.reg[0], half = timer.reg[1];
    if (!half && reg >= 0x24 && reg <= 0x27) {
        const int32_t now = sample_at(t);
        timers_to(now);
        switch (reg) {
        case 0x24: timer.a = (timer.a & 3) | v << 2; break;
        case 0x25: timer.a = (timer.a & 0x3fc) | (v & 3); break;
        case 0x26: timer.b = v; break;
        case 0x27:
            if (v & 1 && !(timer.control & 1)) timer.start_a = now;
            if (v & 2 && !(timer.control & 2)) timer.start_b = now;
            if (v & 0x10) timer.flags &= ~1;
            if (v & 0x20) timer.flags &= ~2;
            timer.control = v;
            break;
        }
        if (reg != 0x27) return;
    }
    note(t, half, reg, v);
}

void sound_fm_reset(int32_t t)
{
    memset(&timer, 0, sizeof timer);
    note(t, 3, 0, 0);
}

uint32_t sound_fm_status(int32_t t)
{
    timers_to(sample_at(t));
    return timer.flags;
}

void sound_psg_write(int32_t t, uint32_t v) { note(t, 2, 0, v); }

// ---- Playing

static struct { const event_t *events; int count, samples; } job;
static int32_t mixed[2 * (1300 + BEFORE)];

void sound_set_player(void (*wait)(void), void (*start)(void)) { wait_player = wait; start_player = start; }

int sound_play(int16_t *out)
{
    int32_t *m = mixed + 2 * BEFORE;    // before them, the last ones of the frame before
    memcpy(mixed, last, sizeof last);
    memset(m, 0, (job.samples + 1) * 2 * sizeof *mixed);    // one more: rounding may touch it
    int at = 0;
    for (int i = 0; i <= job.count; i++) {
        int to = i < job.count ? job.events[i].at : job.samples;
        if (to > job.samples) to = job.samples;
        if (to > at) {
            fm_run(m + 2 * at, to - at);
            psg_run(m + 2 * at, to - at);
            at = to;
        }
        if (i == job.count) break;
        const event_t *e = &job.events[i];
        if (e->what == 3) fm_reset();
        else if (e->what == 2) psg_write(e->value);
        else fm_write(e->what, e->reg, e->value);
    }
    int n = 0;
    // Each sample for the DAC is the mean of what passes in its time: position counts from mixed[0]
    double p = position;
    const float s = step;
    for (; p + step <= job.samples + BEFORE && n < SOUND_MAX; p += step, n++) {
        const int from = (int)p;
        const float part = p - from;
        for (int k = 0; k < 2; k++) {
            float sum = mixed[2 * from + k] * (1 - part);
            float left = s - (1 - part);
            for (int j = from + 1; left > 0; j++, left -= 1) sum += mixed[2 * j + k] * (left < 1 ? left : 1);
            const int v = (int)(sum / s);
            out[2 * n + k] = v > 32767 ? 32767 : v < -32768 ? -32768 : v;
        }
    }
    position = p - job.samples;         // never below 0, as a step is less than BEFORE: nothing is lost between frames
    memcpy(last, mixed + 2 * job.samples, sizeof last);
    return n;
}

void sound_end_frame(int32_t frame_t)
{
    const int32_t samples = (frame_t + rest) / CLOCKS;
    timers_to(samples);
    timer.start_a -= samples;
    timer.start_b -= samples;
    rest = (frame_t + rest) % CLOCKS;
    if (wait_player) wait_player();             // until the frame before has been played
    job.events = events;
    job.count = count;
    job.samples = samples;
    events = events == logs[0] ? logs[1] : logs[0];
    count = 0;
    if (start_player) start_player(); else md.sound_n = sound_play(md.sound);
}

void sound_state(md_part_t part)
{
    part(&timer, sizeof timer);
    part(&rest, sizeof rest);
}

void sound_chips_state(md_part_t part)
{
    fm_state(part);
    psg_state(part);
    part(&position, sizeof position);
    part(last, sizeof last);
}
