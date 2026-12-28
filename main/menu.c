#include "menu.h"
#include "settings.h"
#include <stdio.h>
#include <string.h>

// Black glass and silver, like the console
#define BACK_TOP    0x000000
#define BACK_BOTTOM 0x1c1d20
#define TEXT        0xffffff
#define DIM         0x55575c
#define SOFT        0xaeb2b9
#define WARN        0xffc864
static const glass_t PANEL = { 0x303135, 0x1e1f22, 0x0d0e0f, 0x18191b, 0xd0d4dc, 5, TEXT };
static const glass_t BUTTON = { 0x74777e, 0x3c3e43, 0x131416, 0x303237, 0xf4f6fa, 10, TEXT };
static const glass_t SILVER = { 0xffffff, 0xd0d3d9, 0xa2a6ae, 0xe6e9ee, 0xffffff, 12, 0x0c0d0f };
static const glass_t PRESSED = { 0x8a8e96, 0xacb0b8, 0xc6cad0, 0xf6f7f9, 0xffffff, 8, 0x0c0d0f };     // lit from below: pushed in
static const glass_t FOCUS = { 0x9cccff, 0x3a84e6, 0x123f94, 0x2c72dc, 0xffffff, 12, TEXT };     // where the real buttons are
static const glass_t DANGER = { 0xf48a80, 0xcc362e, 0x98120e, 0xd4342c, 0xffffff, 9, TEXT };
static const glass_t OFF = { 0x28292c, 0x1f2022, 0x141516, 0x1c1d1f, 0xffffff, 2, DIM };

// ---- The bar

enum { GAMES, CONTROLS, SETTINGS, RESET, BAR_BUTTONS };
static const char *const bar_names[BAR_BUTTONS] = { "Games", "Controls", "Settings", "Reset" };
static const char *const bar_icons[BAR_BUTTONS] = { ICON_PLAY, ICON_JOYSTICK, ICON_GEAR, ICON_RESET };

static rect_t bar_rect(int b) { return (rect_t){ 10 + b * 172, 8, 164, MENU_BAR_H - 20 }; }

// ---- The Settings page

#define HEAD_H      64
#define ROW_H       50
#define ROWS        7
#define PAGES       ((SETTINGS_SHOWN + ROWS - 1) / ROWS)
// Buttons: < and > for each row, then these
enum { CLOSE = 2 * ROWS, DEFAULTS, PREVIOUS, NEXT, PAGE_BUTTONS };

static rect_t row_rect(int row) { return (rect_t){ 12, HEAD_H + 4 + row * ROW_H, MENU_W - 24, ROW_H - 6 }; }

static rect_t page_rect(int b)
{
    const int foot = MENU_PAGE_H - 60;
    if (b < 2 * ROWS) {
        rect_t r = row_rect(b / 2);
        return (rect_t){ b & 1 ? r.x + r.w - 92 : r.x + r.w - 372, r.y + 3, 88, r.h - 9 };
    }
    switch (b) {
    case CLOSE: return (rect_t){ MENU_W - 268, 8, 140, HEAD_H - 14 };
    case DEFAULTS: return (rect_t){ 12, foot, 180, 50 };
    case PREVIOUS: return (rect_t){ MENU_W - 292, foot, 130, 50 };
    default: return (rect_t){ MENU_W - 142, foot, 130, 50 };
    }
}

static int setting_of(const menu_t *m, int row) { return m->page_n * ROWS + row; }

static rect_t button_rect(const menu_t *m, int b)
{
    // On the last page Back is where More was: the same spot goes there and back
    rect_t r = page_rect(b == PREVIOUS && m->page_n == PAGES - 1 ? NEXT : b);
    return r;
}

static bool page_has(const menu_t *m, int b)
{
    if (b < 2 * ROWS) return setting_of(m, b / 2) < SETTINGS_SHOWN;
    if (b == PREVIOUS) return m->page_n > 0;
    if (b == NEXT) return m->page_n < PAGES - 1;
    return true;
}

static bool can_step(const menu_t *m, int b)        // < and >: not at the end already
{
    int s = setting_of(m, b / 2);
    return b & 1 ? setting(s) < settings_info[s].count - 1 : setting(s) > 0;
}

// ---- Drawing

// The background inside r: buttons have soft corners, so it has to be put back before each is drawn
static void back(gfx_t *g, rect_t r) { gfx_gradient(g, r, 0, g->h, BACK_TOP, BACK_BOTTOM); }

// A button's face: a shadow under it, or, pressed, moved down onto that. Returns where its text goes
static rect_t face(gfx_t *g, rect_t r, const glass_t *look)
{
    static const glass_t shadow = { 0, 0, 0, 0, 0, 0, 0 };
    if (look == &PRESSED) {
        r.y += 2;
    } else {
        gfx_glass(g, (rect_t){ r.x, r.y + 3, r.w, r.h }, 12, &shadow);
    }
    gfx_glass(g, r, 12, look);
    return r;
}

static void icon_and_text(gfx_t *g, rect_t r, colour_t colour, const char *icon, const char *s)
{
    int w = gfx_text_width(FONT_ICONS, icon) + 6 + gfx_text_width(FONT_SMALL, s), x = r.x + (r.w - w) / 2;
    gfx_text(g, (rect_t){ x, r.y, 40, r.h }, FONT_ICONS, ALIGN_LEFT, colour, icon);
    gfx_text(g, (rect_t){ x, r.y, w, r.h }, FONT_SMALL, ALIGN_RIGHT, colour, s);
}

static void draw_bar_button(menu_t *m, int b)
{
    gfx_t *g = &m->bar;
    rect_t r = bar_rect(b);
    bool pressed = m->view == MENU_BAR && m->down == b && m->inside, sure = b == RESET && m->sure;
    bool on = b == CONTROLS && setting(SET_CONTROLS);
    back(g, (rect_t){ r.x, r.y, r.w, r.h + 3 });
    const glass_t *look = pressed ? &PRESSED : sure ? &DANGER : m->focus == b ? &FOCUS : on ? &SILVER : &BUTTON;
    const colour_t text = look->ink;
    r = face(g, r, look);
    gfx_text(g, (rect_t){ r.x, r.y + 6, r.w, 36 }, FONT_ICONS, ALIGN_CENTRE, text, bar_icons[b]);
    gfx_text(g, (rect_t){ r.x, r.y + 42, r.w, 26 }, FONT_SMALL, ALIGN_CENTRE, text, sure ? "Sure?" : bar_names[b]);
}

// At the right of a header of this height; the American name for American consoles
static void draw_logo(gfx_t *g, int h)
{
    const rect_t r = { MENU_W - LOGO_W - 4, (h - LOGO_H) / 2, LOGO_W, LOGO_H };
    back(g, r);
    gfx_logo(g, r.x, r.y, setting(SET_REGION) == 2);
}

// Under the logo: a battery filled to its level, a bolt over it while it charges, and the percentage;
// without a battery the USB sign
static void draw_battery(menu_t *m)
{
    enum { W = 36, H = 18, NUB = 3, GAP = 5 };
    static const colour_t GREEN = 0x2cb04c, AMBER = 0xf0a020, RED = 0xe03028, EDGE = 0xd0d3d9, INSIDE = 0x0c0d0f;
    gfx_t *g = &m->bar;
    const rect_t r = { MENU_W - LOGO_W - 4, LOGO_H + 7, LOGO_W, 24 };
    back(g, r);
    if (m->battery == -1) gfx_text(g, r, FONT_ICONS, ALIGN_CENTRE, EDGE, ICON_USB);
    if (m->battery < 0) return;
    char s[16];
    snprintf(s, sizeof s, "%d%%", m->battery);
    const int text = gfx_text_width(FONT_SMALL, s), x = r.x + (r.w - W - NUB - GAP - text) / 2, y = r.y + (r.h - H) / 2;
    static const glass_t body = { EDGE, EDGE, EDGE, EDGE, EDGE, 0, TEXT };
    gfx_glass(g, (rect_t){ x, y, W, H }, 4, &body);
    gfx_fill(g, (rect_t){ x + W, y + 5, NUB, H - 10 }, EDGE);
    gfx_fill(g, (rect_t){ x + 2, y + 2, W - 4, H - 4 }, INSIDE);
    const int full = (m->battery * (W - 6) + 99) / 100;         // a little is left until it is 0
    gfx_fill(g, (rect_t){ x + 3, y + 3, full, H - 6 }, m->battery <= 12 ? RED : m->battery <= 30 ? AMBER : GREEN);
    if (m->charging) gfx_text(g, (rect_t){ x, y, W, H }, FONT_ICONS, ALIGN_CENTRE, TEXT, ICON_BOLT);
    gfx_text(g, (rect_t){ x + W + NUB + GAP, r.y, text, r.h }, FONT_SMALL, ALIGN_LEFT, m->battery <= 12 && !m->charging ? RED : TEXT, s);
}

static void draw_bar(menu_t *m)
{
    gfx_t *g = &m->bar;
    back(g, (rect_t){ 0, 0, MENU_W, MENU_BAR_H });
    draw_logo(g, LOGO_H + 8);
    draw_battery(m);
    gfx_fill(g, (rect_t){ 0, MENU_BAR_H - 2, MENU_W, 1 }, 0xb4b8c0);       // its lower edge catches the light
    gfx_fill(g, (rect_t){ 0, MENU_BAR_H - 1, MENU_W, 1 }, 0);
    for (int b = 0; b < BAR_BUTTONS; b++) draw_bar_button(m, b);
}

static void draw_page_button(menu_t *m, int b)
{
    if (!page_has(m, b)) return;
    gfx_t *g = &m->page;
    rect_t r = button_rect(m, b), under = { r.x, r.y, r.w, r.h + 3 };
    const glass_t *pressed = m->down == b && m->inside ? &PRESSED : m->focus == b ? &FOCUS : NULL;
    if (b < 2 * ROWS) {
        rect_t row = row_rect(b / 2);
        bool can = can_step(m, b);
        gfx_glass_inside(g, under, row.y, row.h, &PANEL);
        const glass_t *look = pressed == &FOCUS ? pressed : !can ? &OFF : pressed ? pressed : &BUTTON;
        r = face(g, r, look);
        gfx_text(g, r, FONT_ICONS, ALIGN_CENTRE, look->ink, b & 1 ? ICON_RIGHT : ICON_LEFT);
        return;
    }
    back(g, under);
    const glass_t *look = pressed ? pressed : b == CLOSE ? &SILVER : &BUTTON;
    r = face(g, r, look);
    switch (b) {
    case CLOSE: icon_and_text(g, r, look->ink, ICON_TICK, "Done"); break;
    case DEFAULTS: icon_and_text(g, r, look->ink, ICON_RESET, "Defaults"); break;
    case PREVIOUS: icon_and_text(g, r, look->ink, ICON_LEFT, "Back"); break;
    case NEXT: icon_and_text(g, r, look->ink, ICON_RIGHT, "More"); break;
    }
}

static void draw_value(menu_t *m, int row)
{
    char s[32];
    rect_t l = page_rect(2 * row), r = page_rect(2 * row + 1), p = row_rect(row);
    rect_t v = { l.x + l.w + 4, l.y, r.x - l.x - l.w - 8, l.h };
    setting_text(setting_of(m, row), s, sizeof s);
    gfx_glass_inside(&m->page, v, p.y, p.h, &PANEL);
    gfx_text(&m->page, v, FONT_SMALL, ALIGN_CENTRE, TEXT, s);
    draw_page_button(m, 2 * row);
    draw_page_button(m, 2 * row + 1);
}

static void draw_settings(menu_t *m)
{
    gfx_t *g = &m->page;
    back(g, (rect_t){ 0, 0, MENU_W, MENU_PAGE_H });
    draw_logo(g, HEAD_H);
    gfx_text(g, (rect_t){ 20, 0, 40, HEAD_H }, FONT_ICONS, ALIGN_LEFT, TEXT, ICON_GEAR);
    gfx_text(g, (rect_t){ 64, 0, 400, HEAD_H }, FONT_BIG, ALIGN_LEFT, TEXT, "Settings");
    for (int row = 0; row < ROWS && setting_of(m, row) < SETTINGS_SHOWN; row++) {
        const setting_info_t *s = &settings_info[setting_of(m, row)];
        rect_t r = row_rect(row);
        gfx_glass(g, r, 12, &PANEL);
        gfx_text(g, (rect_t){ r.x + 16, r.y, 40, r.h }, FONT_ICONS, ALIGN_LEFT, SOFT, s->icon);
        gfx_text(g, (rect_t){ r.x + 62, r.y, 330, r.h }, FONT_SMALL, ALIGN_LEFT, TEXT, s->name);
        draw_value(m, row);
    }
    for (int b = CLOSE; b < PAGE_BUTTONS; b++) draw_page_button(m, b);
    if (m->no_card) {
        gfx_text(g, (rect_t){ 200, MENU_PAGE_H - 60, 580, 50 }, FONT_SMALL, ALIGN_CENTRE, WARN, "No SD card: these will not be kept");
    } else if (PAGES > 1) {
        char s[32];
        snprintf(s, sizeof s, "Page %d of %d", m->page_n + 1, PAGES);
        gfx_text(g, (rect_t){ 200, MENU_PAGE_H - 60, 290, 50 }, FONT_SMALL, ALIGN_CENTRE, SOFT, s);
    }
}

// ---- The Games page: two columns of files, then these buttons

#define FILE_ROWS   7
#define FILES_SHOWN (2 * FILE_ROWS)
enum { G_CLOSE = FILES_SHOWN, G_UP, G_PREVIOUS, G_NEXT, GAMES_BUTTONS };

static rect_t games_rect(int b)
{
    if (b < FILES_SHOWN) return (rect_t){ 12 + b / FILE_ROWS * 392, HEAD_H + 4 + b % FILE_ROWS * 50, 384, 46 };
    return page_rect(b == G_CLOSE ? CLOSE : b == G_UP ? DEFAULTS : b == G_PREVIOUS ? PREVIOUS : NEXT);
}

static int files_pages(const menu_t *m) { return m->files->count ? (m->files->count + FILES_SHOWN - 1) / FILES_SHOWN : 1; }

static bool games_has(const menu_t *m, int b)
{
    if (b < FILES_SHOWN) return m->files_page * FILES_SHOWN + b < m->files->count;
    if (b == G_UP) return m->folder[m->root];
    if (b == G_PREVIOUS) return m->files_page > 0;
    if (b == G_NEXT) return m->files_page < files_pages(m) - 1;
    return true;
}

static void draw_games_button(menu_t *m, int b)
{
    if (!games_has(m, b)) return;
    gfx_t *g = &m->page;
    rect_t r = games_rect(b);
    back(g, (rect_t){ r.x, r.y, r.w, r.h + 3 });
    const glass_t *look = m->down == b && m->inside ? &PRESSED : m->focus == b ? &FOCUS : b == G_CLOSE ? &SILVER : &BUTTON;
    r = face(g, r, look);
    if (b < FILES_SHOWN) {
        int i = m->files_page * FILES_SHOWN + b;
        file_kind_t kind = files_kind(m->files, i);
        gfx_text(g, (rect_t){ r.x + 12, r.y, 40, r.h }, FONT_ICONS, ALIGN_LEFT, look == &BUTTON ? SOFT : look->ink,
                 kind == FILE_FOLDER ? ICON_FOLDER : ICON_PLAY);
        gfx_text(g, (rect_t){ r.x + 54, r.y, r.w - 64, r.h }, FONT_SMALL, ALIGN_LEFT, look->ink, m->files->name[i]);
        return;
    }
    switch (b) {
    case G_CLOSE: icon_and_text(g, r, look->ink, ICON_TICK, "Close"); break;
    case G_UP: icon_and_text(g, r, look->ink, ICON_UP, "Up"); break;
    case G_PREVIOUS: icon_and_text(g, r, look->ink, ICON_LEFT, "Back"); break;
    case G_NEXT: icon_and_text(g, r, look->ink, ICON_RIGHT, "More"); break;
    }
}

static void draw_games(menu_t *m)
{
    gfx_t *g = &m->page;
    back(g, (rect_t){ 0, 0, MENU_W, MENU_PAGE_H });
    draw_logo(g, HEAD_H);
    gfx_text(g, (rect_t){ 20, 0, 40, HEAD_H }, FONT_ICONS, ALIGN_LEFT, TEXT, ICON_PLAY);
    gfx_text(g, (rect_t){ 64, 0, 450, HEAD_H }, FONT_BIG, ALIGN_LEFT, TEXT,
             m->folder[m->root] ? strrchr(m->folder, '/') + 1 : "SD card");
    for (int b = 0; b < GAMES_BUTTONS; b++) draw_games_button(m, b);
    if (!m->files->count)
        gfx_text(g, (rect_t){ 0, 180, MENU_W, 60 }, FONT_BIG, ALIGN_CENTRE, SOFT, m->message ? m->message : "No games in here");
    char s[48];
    rect_t foot = { 200, MENU_PAGE_H - 60, 300, 50 };
    if (m->message && m->files->count) {
        gfx_text(g, foot, FONT_SMALL, ALIGN_CENTRE, WARN, m->message);
    } else if (files_pages(m) > 1) {
        snprintf(s, sizeof s, "Page %d of %d%s", m->files_page + 1, files_pages(m), m->files->more ? " (not all)" : "");
        gfx_text(g, foot, FONT_SMALL, ALIGN_CENTRE, SOFT, s);
    }
}

static void open_folder(menu_t *m)      // m->folder has changed
{
    m->files_page = 0;
    m->message = files_read(m->files, m->folder) ? NULL : "Cannot read the SD card";
}

void menu_games(menu_t *m, const char *root, const char *start, const char *problem)
{
    m->view = MENU_GAMES;
    m->message = problem;
    m->root = strlen(root);
    if (problem) {
        m->files->count = 0;
        m->folder[0] = 0;                                   // the next card may be another one
        snprintf(m->folder, sizeof m->folder, "%s", root);
    } else {
        int page = m->files_page;
        bool been = m->folder[0] && m->folder[m->root] && files_read(m->files, m->folder);
        if (!been) {
            snprintf(m->folder, sizeof m->folder, "%s", start);
            open_folder(m);
            if (m->message) {                               // there is no such folder on this card
                snprintf(m->folder, sizeof m->folder, "%s", root);
                open_folder(m);
            }
        } else {
            m->files_page = page < files_pages(m) ? page : 0;
        }
    }
    const int last = m->chosen - m->files_page * FILES_SHOWN;      // begin where the last game was
    m->focus = !m->keys ? -1 : last >= 0 && last < FILES_SHOWN && games_has(m, last) ? last : games_has(m, 0) ? 0 : G_CLOSE;
    draw_games(m);
}

bool menu_path(const menu_t *m, char *out, int size)
{
    return snprintf(out, size, "%s/%s", m->folder, m->files->name[m->chosen]) < size;
}

void menu_loaded(menu_t *m, const char *problem)
{
    m->message = problem;
    if (problem) draw_games(m);
    else m->view = MENU_CLOSED;
}

static menu_action_t games_tap(menu_t *m, int b)
{
    m->message = NULL;
    if (b < FILES_SHOWN) {
        m->chosen = m->files_page * FILES_SHOWN + b;
        if (files_kind(m->files, m->chosen) != FILE_FOLDER) return MENU_LOAD;
        int n = strlen(m->folder);
        if (snprintf(m->folder + n, sizeof m->folder - n, "/%s", m->files->name[m->chosen]) >= (int)sizeof m->folder - n) {
            m->folder[n] = 0;
            m->message = "That name is too long";
        } else {
            open_folder(m);
        }
    }
    switch (b) {
    case G_CLOSE: m->view = MENU_CLOSED; return MENU_NOTHING;
    case G_UP:
        *strrchr(m->folder, '/') = 0;
        open_folder(m);
        break;
    case G_PREVIOUS: m->files_page--; break;
    case G_NEXT: m->files_page++; break;
    }
    if (m->focus >= 0 && (b < FILES_SHOWN || b == G_UP || !games_has(m, m->focus))) m->focus = games_has(m, 0) ? 0 : G_UP;
    draw_games(m);
    return MENU_NOTHING;
}

// ---- Touch, and real buttons

static int button_count(const menu_t *m)
{
    return m->view == MENU_BAR ? BAR_BUTTONS : m->view == MENU_SETTINGS ? PAGE_BUTTONS : m->view == MENU_GAMES ? GAMES_BUTTONS : 0;
}

static bool has(const menu_t *m, int b) { return m->view == MENU_BAR || (m->view == MENU_SETTINGS ? page_has(m, b) : games_has(m, b)); }

static rect_t rect_of(const menu_t *m, int b)
{
    return m->view == MENU_BAR ? bar_rect(b) : m->view == MENU_SETTINGS ? button_rect(m, b) : games_rect(b);
}

static int button_at(const menu_t *m, int x, int y)
{
    for (int b = 0; b < button_count(m); b++)
        if (has(m, b) && in_rect(rect_of(m, b), x, y)) return b;
    return -1;
}
static void redraw(menu_t *m, int b)
{
    if (b < 0) return;
    if (m->view == MENU_BAR) draw_bar_button(m, b);
    else if (m->view == MENU_SETTINGS) draw_page_button(m, b);
    else if (m->view == MENU_GAMES) draw_games_button(m, b);
}

static menu_action_t bar_tap(menu_t *m, int b)
{
    bool was_sure = m->sure;
    if (b == CONTROLS) setting_set(SET_CONTROLS, !setting(SET_CONTROLS));
    m->sure = b == RESET && !was_sure;
    if (m->sure || was_sure) draw_bar_button(m, RESET);
    if (m->sure) return MENU_NOTHING;               // it asks first
    m->view = MENU_CLOSED;
    if (b == SETTINGS) {
        m->view = MENU_SETTINGS;
        m->page_n = 0;
        m->focus = m->keys ? 0 : -1;
        draw_settings(m);
    }
    return b == GAMES ? MENU_OPEN_GAMES : b == RESET ? MENU_RESET : MENU_NOTHING;
}

static void page_tap(menu_t *m, int b)
{
    if (b < 2 * ROWS) {
        int s = setting_of(m, b / 2);
        setting_set(s, setting(s) + (b & 1 ? 1 : -1));
        draw_value(m, b / 2);
        if (s == SET_REGION) draw_logo(&m->page, HEAD_H);
        return;
    }
    switch (b) {
    case CLOSE: m->view = MENU_CLOSED; return;
    case DEFAULTS: settings_defaults(); break;
    case PREVIOUS: m->page_n--; break;
    case NEXT: m->page_n++; break;
    }
    if (m->focus >= 0 && !page_has(m, m->focus)) m->focus = 0;
    draw_settings(m);
}

static void focus_on(menu_t *m, int b)
{
    const int was = m->focus;
    m->focus = b;
    redraw(m, was);
    redraw(m, b);
}

// The nearest button that way, or -1
static int neighbour(const menu_t *m, menu_key_t key)
{
    const rect_t f = rect_of(m, m->focus);
    int best = -1, best_far = 1 << 30;
    for (int b = 0; b < button_count(m); b++) {
        if (b == m->focus || !has(m, b)) continue;
        const rect_t r = rect_of(m, b);
        const int dx = r.x + r.w / 2 - f.x - f.w / 2, dy = r.y + r.h / 2 - f.y - f.h / 2;
        const bool across = key == MENU_KEY_LEFT || key == MENU_KEY_RIGHT;
        const int on = key == MENU_KEY_LEFT ? -dx : key == MENU_KEY_RIGHT ? dx : key == MENU_KEY_UP ? -dy : dy;
        const int aside = across ? dy : dx, far = on * 4 + (aside < 0 ? -aside : aside);
        if (on < 12 || (across && aside * aside > 30 * 30)) continue;       // sideways: only in the same row
        if (far < best_far) { best = b; best_far = far; }
    }
    return best;
}

static menu_action_t press(menu_t *m, int b)
{
    if (!has(m, b)) return MENU_NOTHING;
    if (m->view == MENU_BAR) return bar_tap(m, b);
    if (m->view == MENU_GAMES) return games_tap(m, b);
    page_tap(m, b);
    return MENU_NOTHING;
}

menu_action_t menu_key(menu_t *m, menu_key_t key)
{
    if (m->touching) return MENU_NOTHING;
    m->keys = true;
    if (key == MENU_KEY_MENU || m->view == MENU_CLOSED) {
        const bool open = key == MENU_KEY_MENU && m->view == MENU_CLOSED;
        if (open) {
            m->sure = false;
            m->focus = 0;
            draw_bar(m);
        }
        m->view = open ? MENU_BAR : MENU_CLOSED;
        return MENU_NOTHING;
    }
    if (key == MENU_KEY_BACK) {
        if (m->view == MENU_GAMES && games_has(m, G_UP)) return press(m, G_UP);
        m->view = MENU_CLOSED;
        return MENU_NOTHING;
    }
    if (m->focus < 0) {                                     // it only shows itself
        focus_on(m, has(m, 0) ? 0 : m->view == MENU_GAMES ? G_CLOSE : CLOSE);
        return MENU_NOTHING;
    }
    if (key == MENU_KEY_OK) return press(m, m->focus);
    const bool side = key == MENU_KEY_LEFT || key == MENU_KEY_RIGHT;
    if (m->view == MENU_SETTINGS && m->focus < 2 * ROWS && side) {     // changes the value in this row
        focus_on(m, (m->focus & ~1) + (key == MENU_KEY_RIGHT));
        return press(m, m->focus);
    }
    const int b = neighbour(m, key);
    if (b >= 0) {
        if (m->view == MENU_BAR && m->sure) {
            m->sure = false;
            draw_bar_button(m, RESET);
        }
        focus_on(m, b);
    } else if (m->view == MENU_GAMES && m->focus < FILES_SHOWN && side) {      // past the edge: the next page
        return press(m, key == MENU_KEY_LEFT ? G_PREVIOUS : G_NEXT);
    }
    return MENU_NOTHING;
}

menu_action_t menu_update(menu_t *m, const touch_point_t *points, int n)
{
    if (n > 0 && !m->touching) {                    // a finger goes down
        m->touching = true;
        m->keys = false;
        focus_on(m, -1);
        m->down = button_at(m, points[0].x, points[0].y);
        m->inside = m->down >= 0;
        if (m->view == MENU_CLOSED) {
            m->view = MENU_BAR;
            m->sure = false;
            draw_bar(m);
        } else if (m->view == MENU_BAR && points[0].y >= MENU_BAR_H) {
            m->view = MENU_CLOSED;
        } else {
            redraw(m, m->down);
        }
    } else if (n > 0 && m->down >= 0) {             // it moves
        bool inside = button_at(m, points[0].x, points[0].y) == m->down;
        if (inside != m->inside) {
            m->inside = inside;
            redraw(m, m->down);
        }
    } else if (n == 0 && m->touching) {             // it is lifted
        int b = m->inside ? m->down : -1, was = m->down;
        m->touching = m->inside = false;
        m->down = -1;
        redraw(m, was);
        if (b >= 0 && m->view == MENU_BAR) return bar_tap(m, b);
        if (b >= 0 && m->view == MENU_SETTINGS) page_tap(m, b);
        else if (b >= 0 && m->view == MENU_GAMES) return games_tap(m, b);
    }
    return MENU_NOTHING;
}

void menu_battery(menu_t *m, int percent, bool charging)
{
    if (percent == m->battery && charging == m->charging) return;
    m->battery = percent;
    m->charging = charging;
    draw_battery(m);
}

void menu_init(menu_t *m, uint16_t *bar, uint16_t *page, files_t *files)
{
    *m = (menu_t){ .bar = { bar, MENU_W, MENU_BAR_H }, .page = { page, MENU_W, MENU_PAGE_H }, .down = -1, .focus = -1, .battery = -2, .files = files };
    draw_bar(m);
    draw_settings(m);
}
