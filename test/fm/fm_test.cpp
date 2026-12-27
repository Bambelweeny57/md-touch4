// Our YM2612 against ymfm (for this test only, from the vgm-soundcard repo): random sounds, one
// feature at a time. Tells how much of ymfm's signal the difference is, in dB: -40 is 1%
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include "ymfm_opn.h"
extern "C" {
#include "chips.h"
}

enum { N = 26700 };             // half a second
struct Writes { std::vector<std::array<int, 4>> w; void at(int t, int part, int reg, int v) { w.push_back({ t, part, reg, v }); } };
static int rnd(int n) { return rand() % n; }

struct Options { int alg = -1; bool fb = false, dt = false, eg = false, am = false, pm = false, ssg = false, special = false, ks = false; };

static Writes sound(const Options &o)
{
    Writes s;
    s.at(0, 0, 0x22, o.am || o.pm ? 8 | rnd(8) : 0);
    s.at(0, 0, 0x27, o.special ? 0x40 : 0);
    const int c = o.special ? 2 : rnd(3);
    for (int i = 0; i < 4; i++) {
        const int r = c + 4 * i;
        s.at(0, 0, 0x30 + r, (o.dt ? rnd(8) << 4 : 0) | rnd(6));
        s.at(0, 0, 0x40 + r, i == 3 ? rnd(10) : 10 + rnd(40));
        s.at(0, 0, 0x50 + r, (o.ks ? rnd(4) << 6 : 0) | (o.eg ? 8 + rnd(24) : 31));
        s.at(0, 0, 0x60 + r, (o.am ? 0x80 : 0) | (o.eg || o.ssg ? 4 + rnd(20) : 0));
        s.at(0, 0, 0x70 + r, o.eg || o.ssg ? rnd(20) : 0);
        s.at(0, 0, 0x80 + r, (o.eg || o.ssg ? rnd(16) << 4 : 0) | (4 + rnd(12)));
        s.at(0, 0, 0x90 + r, o.ssg ? 8 | rnd(8) : 0);
    }
    s.at(0, 0, 0xb0 + c, (o.alg < 0 ? rnd(8) : o.alg) | (o.fb ? rnd(8) << 3 : 0));
    s.at(0, 0, 0xb4 + c, 0xc0 | (o.am ? rnd(4) << 4 : 0) | (o.pm ? rnd(8) : 0));
    s.at(0, 0, 0xa4 + c, (2 + rnd(4)) << 3 | rnd(8));
    s.at(0, 0, 0xa0 + c, rnd(256));
    if (o.special)
        for (int i = 0; i < 3; i++) { s.at(0, 0, 0xac + i, (2 + rnd(4)) << 3 | rnd(8)); s.at(0, 0, 0xa8 + i, rnd(256)); }
    s.at(2, 0, 0x28, 0xf0 | c);
    s.at(N * 2 / 3, 0, 0x28, c);
    return s;
}

static double compare(const Writes &s)
{
    static bool ready;
    if (!ready) { fm_init(); ready = true; }
    fm_reset();
    std::vector<double> a(N), b(N);
    size_t k = 0;
    for (int t = 0; t < N; t++) {
        for (; k < s.w.size() && s.w[k][0] <= t; k++) fm_write(s.w[k][1], s.w[k][2], s.w[k][3]);
        int32_t out[2] = { 0, 0 };
        fm_run(out, 1);
        a[t] = out[0];
    }
    ymfm::ymfm_interface intf;
    ymfm::ym3438 chip(intf);
    chip.reset();
    k = 0;
    for (int t = 0; t < N; t++) {
        for (; k < s.w.size() && s.w[k][0] <= t; k++) {
            chip.write(s.w[k][1] * 2, s.w[k][2]);
            chip.write(s.w[k][1] * 2 + 1, s.w[k][3]);
        }
        ymfm::ym3438::output_data d;
        chip.generate(&d);
        b[t] = d.data[0];
    }
    double best = 1e9;
    for (int lag = -4; lag <= 4; lag++) {
        double ab = 0, aa = 0, ma = 0, mb = 0;
        for (int t = 8; t < N - 8; t++) { ma += a[t]; mb += b[t + lag]; }
        ma /= N - 16; mb /= N - 16;
        double bb = 0;
        for (int t = 8; t < N - 8; t++) { const double x = a[t] - ma, y = b[t + lag] - mb; ab += x * y; aa += x * x; bb += y * y; }
        if (bb < 1) return -99;
        if (aa < 1) return 0;
        const double d = 10 * log10(fmax(1e-10, 1 - ab * ab / (aa * bb)));
        if (d < best) best = d;
    }
    return best;
}

int main()
{
    struct { const char *name; Options o; } tests[] = {
        { "algorithm 7 (plain)", { 7 } }, { "algorithm 0", { 0 } }, { "algorithm 1", { 1 } }, { "algorithm 2", { 2 } }, { "algorithm 3", { 3 } },
        { "algorithm 4", { 4 } }, { "algorithm 5", { 5 } }, { "algorithm 6", { 6 } }, { "feedback", { 7, true } },
        { "detune", { 7, false, true } }, { "envelopes", { 7, false, false, true } },
        { "key scaling", { 7, false, false, true, false, false, false, false, true } },
        { "LFO AM", { 7, false, false, false, true } }, { "LFO PM", { 7, false, false, false, false, true } },
        { "SSG-EG", { 7, false, false, false, false, false, true } }, { "channel 3 special", { 7, false, false, false, false, false, false, true } },
        { "everything but SSG", { -1, true, true, true, true, true, false, false, true } },
    };
    for (auto &t : tests) {
        std::vector<double> r;
        for (int i = 0; i < 40; i++) { srand(i + 1); r.push_back(compare(sound(t.o))); }
        std::sort(r.begin(), r.end());
        printf("%-22s median %6.1f dB, worst %6.1f, 10%% over %6.1f\n", t.name, r[20], r[39], r[35]);
    }
}
