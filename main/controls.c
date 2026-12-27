#include "controls.h"
#include "md.h"

typedef struct { int x, y, r; uint32_t bit; const char *name; } button_t;
static const button_t buttons[6] = {
    { 588, 424, 40, PAD_A, "A" }, { 670, 382, 40, PAD_B, "B" }, { 752, 340, 40, PAD_C, "C" },
    { 566, 332, 31, PAD_X, "X" }, { 644, 290, 31, PAD_Y, "Y" }, { 722, 248, 31, PAD_Z, "Z" },
};
enum { STICK_X = 116, STICK_Y = 352, STICK_R = 104, STICK_DEAD = 20 };

rect_t controls_rect(int part)
{
    static const rect_t rects[CONTROLS_PARTS] = { { 8, 244, 216, 216 }, { 528, 212, 272, 260 }, { 712, 8, 88, 48 } };
    return rects[part];
}

static int square(int v) { return v * v; }

static uint32_t direction(int x, int y)     // from the middle of the stick
{
    if (square(x) + square(y) < square(STICK_DEAD)) return 0;
    uint32_t b = 0;                         // eight parts, the diagonal ones a little narrower
    const int ax = x < 0 ? -x : x, ay = y < 0 ? -y : y;
    if (ax * 2 > ay) b |= x < 0 ? PAD_LEFT : PAD_RIGHT;
    if (ay * 2 > ax) b |= y < 0 ? PAD_UP : PAD_DOWN;
    return b;
}

static uint32_t at(const touch_point_t *p, bool six)
{
    const rect_t s = controls_rect(CONTROLS_START);
    if (p->x >= s.x - 10 && p->y < s.y + s.h + 14) return PAD_START;
    if (p->x < 290 && p->y > 170) return direction(p->x - STICK_X, p->y - STICK_Y);
    uint32_t b = 0;
    for (int i = 0; i < (six ? 6 : 3); i++)             // between two of them: both
        if (square(p->x - buttons[i].x) + square(p->y - buttons[i].y) < square(buttons[i].r + 14)) b |= buttons[i].bit;
    return b;
}

uint32_t controls_buttons(const touch_point_t *points, int n, bool six)
{
    uint32_t b = 0;
    for (int i = 0; i < n; i++) b |= at(&points[i], six);
    return b;
}

bool controls_want(const touch_point_t *p, bool six)
{
    if (p->x < 260 && p->y > 200) return true;
    if (p->x > 530 && p->y > (six ? 210 : 280)) return true;
    return at(p, six);
}

// ---- Looks: black glass with silver rims, like the menu. What is pressed is silver

typedef struct { int body, rim, mark; } look_t;         // how solid each is, of 255
static const look_t looks[3] = { { 60, 120, 150 }, { 115, 180, 210 }, { 190, 255, 255 } };

static uint32_t *out;           // of the part being drawn
static rect_t area;

// A grey over what is there already. x, y: in the view
static void add(int x, int y, int grey, int a)
{
    x -= area.x;
    y -= area.y;
    if (x < 0 || y < 0 || x >= area.w || y >= area.h || a <= 0) return;
    uint32_t *p = &out[(area.w - 1 - x) * area.h + y];
    const int under = (*p >> 24) * (255 - a) / 255, all = a + under;
    const int c = (grey * a + (int)(*p & 255) * under) / all;
    *p = (uint32_t)all << 24 | c << 16 | c << 8 | c;
}

static int root(int v)          // of a square distance, in 16ths
{
    int r = 0;
    for (int b = 1 << 12; b; b >>= 1)
        if ((r + b) * (r + b) <= v * 256) r += b;
    return r;
}

static int between(int from, int to, int at, int of) { return at <= 0 ? from : at >= of ? to : from + (to - from) * at / of; }

// The grey of glass at x, y from its middle; r: half its height. The light falls in a bow over the upper part
static int glass(int x, int y, int r, bool lit)
{
    const bool shine = square(x) + square(y + r * 9 / 8) < square(r * 5 / 4);
    if (lit) return shine ? between(255, 214, y + r, r) : between(166, 240, y + r / 8, r);
    return shine ? between(150, 62, y + r, r) : between(8, 44, y + r / 8, r);
}

// A pixel of something with a rim, d 16ths of a pixel inside its edge
static void edged(int x, int y, int d, int grey, int body, int rim_grey, int rim)
{
    if (d <= 0) return;
    const int soft = d < 16 ? d : 16, edge = d < 32 ? 16 : d < 48 ? 48 - d : 0;
    add(x, y, (grey * (16 - edge) + rim_grey * edge) / 16, (body * (16 - edge) + rim * edge) / 16 * soft / 16);
}

static void disc(int cx, int cy, int r, bool lit, int body, int rim)
{
    for (int y = -r; y <= r; y++)
        for (int x = -r; x <= r; x++)
            edged(cx + x, cy + y, r * 16 - root(square(x) + square(y)), glass(x, y, r, lit), body, between(255, 150, y + r, 2 * r), rim);
}

enum { ARM = 27, REACH = 86 };                  // the cross: half as wide, and how far out

static void cross(uint32_t down, const look_t *k)
{
    static const struct { int x, y; uint32_t bit; } arms[4] = { { 0, -1, PAD_UP }, { 0, 1, PAD_DOWN }, { -1, 0, PAD_LEFT }, { 1, 0, PAD_RIGHT } };
    for (int y = -REACH; y <= REACH; y++)
        for (int x = -REACH; x <= REACH; x++) {
            const int ax = x < 0 ? -x : x, ay = y < 0 ? -y : y, side = ax < ay ? ax : ay, far = ax < ay ? ay : ax;
            if (side > ARM) continue;
            int d = REACH - far;
            if (far > ARM && ARM - side < d) d = ARM - side;
            if (far <= ARM) d = 99;                         // the middle has no edge, but where two arms meet
            const uint32_t bit = far <= ARM / 2 ? 0 : ax > ay ? (x < 0 ? PAD_LEFT : PAD_RIGHT) : (y < 0 ? PAD_UP : PAD_DOWN);
            const bool lit = down & bit;
            edged(STICK_X + x, STICK_Y + y, d * 16 + 8, glass(x, y, REACH, lit), k->body, between(240, 130, y + REACH, 2 * REACH), k->rim * 3 / 4);
        }
    for (int n = 0; n < 4; n++) {
        const int dx = arms[n].x, dy = arms[n].y, cx = STICK_X + dx * 62, cy = STICK_Y + dy * 62;
        for (int i = 0; i < 16; i++)                        // an arrow, from its point on
            for (int j = -i; j <= i; j++)
                add(cx + dx * (8 - i) + dy * j, cy + dy * (8 - i) + dx * j, down & arms[n].bit ? 16 : 235, k->mark);
    }
}

static void text(rect_t r, font_t font, const char *s, int grey, int a)
{
    static uint16_t px[88 * 80];
    gfx_t g = { px, r.w, r.h };
    gfx_fill(&g, (rect_t){ 0, 0, r.w, r.h }, 0);
    gfx_text(&g, (rect_t){ 0, 0, r.w, r.h }, font, ALIGN_CENTRE, 0xffffff, s);
    for (int y = 0; y < r.h; y++)
        for (int x = 0; x < r.w; x++) {
            const int v = px[y * r.w + x] >> 5 & 63;
            if (v) add(r.x + x, r.y + y, grey, a * v / 63);
        }
}

void controls_draw(int part, uint32_t down, bool six, int strength, uint32_t *argb)
{
    const look_t *k = &looks[strength];
    const int solid = k->body < 170 ? 170 : k->body;        // of what is pressed
    out = argb;
    area = controls_rect(part);
    for (int i = 0; i < area.w * area.h; i++) argb[i] = 0;
    if (part == CONTROLS_LEFT) {
        disc(STICK_X, STICK_Y, STICK_R, false, k->body * 5 / 8, k->rim);
        cross(down, k);
    } else if (part == CONTROLS_RIGHT) {
        for (int i = 0; i < (six ? 6 : 3); i++) {
            const button_t *b = &buttons[i];
            const bool on = down & b->bit;
            disc(b->x, b->y, b->r, on, on ? solid : k->body, on ? 255 : k->rim);
            text((rect_t){ b->x - b->r, b->y - b->r, 2 * b->r, 2 * b->r }, FONT_BIG, b->name, on ? 12 : 255, on ? 255 : k->mark);
        }
    } else {
        const bool on = down & PAD_START;
        const int w = area.w, h = area.h, r = h / 2;        // round ends
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                const int in = x < r ? r - x : x >= w - r ? x - (w - r) + 1 : 0, up = y - r;
                edged(area.x + x, area.y + y, r * 16 - root(square(in) + square(up)), glass(0, up, r, on), on ? solid : k->body,
                      between(255, 150, y, h), on ? 255 : k->rim);
            }
        text(area, FONT_SMALL, "START", on ? 12 : 255, on ? 255 : k->mark);
    }
}
