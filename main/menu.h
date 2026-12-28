// The menu: a bar at the top of the screen, and full screen pages. Draws into its own pictures and
// says how much of them to show; ui.c does the showing. No ESP32 code: tested on the PC (test/menu/).
//
// A tap on the picture brings the bar down, another puts it away.
#pragma once
#include <stdbool.h>
#include "files.h"
#include "gfx.h"
#include "touch_point.h"

#define MENU_W          800
#define MENU_BAR_H      92
#define MENU_PAGE_H     480

typedef enum { MENU_CLOSED, MENU_BAR, MENU_SETTINGS, MENU_GAMES } menu_view_t;
typedef enum {
    MENU_NOTHING, MENU_RESET,
    MENU_OPEN_GAMES,                // see to the card, then call menu_games
    MENU_LOAD,                      // load the file menu_path gives, then call menu_loaded
} menu_action_t;

typedef enum { MENU_KEY_UP, MENU_KEY_DOWN, MENU_KEY_LEFT, MENU_KEY_RIGHT, MENU_KEY_OK, MENU_KEY_BACK, MENU_KEY_MENU } menu_key_t;

typedef struct {
    menu_view_t view;
    gfx_t bar, page;                // MENU_W x MENU_BAR_H and MENU_W x MENU_PAGE_H
    int page_n;                     // of the settings, if they need several
    bool sure;                      // RESET has been tapped once
    bool touching;
    int down;                       // the button under the finger since it went down, or -1
    bool inside;                    // and whether the finger is on it now
    bool keys;                      // worked with real buttons, not fingers:
    int focus;                      // the button that OK presses, or -1
    bool no_card;                   // the Settings page says that they will not be kept
    files_t *files;                 // the folder on the Games page
    char folder[256];
    int root;                       // length of the part of it that is the card itself
    int files_page;
    int chosen;                     // the file to load
    int battery;                    // percent, or -1: there is none, so on USB power, or -2: not known yet
    bool charging;
    const char *message;            // at the foot of the Games page, or NULL
} menu_t;

void menu_init(menu_t *m, uint16_t *bar, uint16_t *page, files_t *files);
// The fingers now. A button acts when the finger leaves the screen on it
menu_action_t menu_update(menu_t *m, const touch_point_t *points, int n);
// A real button goes down. MENU_KEY_MENU opens the bar, and closes everything
menu_action_t menu_key(menu_t *m, menu_key_t key);
// Open the Games page: at the folder start (inside root), or where it was the last time. problem: why
// there are no files to show, or NULL
void menu_games(menu_t *m, const char *root, const char *start, const char *problem);
bool menu_path(const menu_t *m, char *out, int size);   // of the file chosen; false: too long
void menu_loaded(menu_t *m, const char *problem);       // NULL: it is loaded, and the page closes
void menu_battery(menu_t *m, int percent, bool charging);
static inline bool menu_pauses(const menu_t *m) { return m->view > MENU_BAR; }     // the game waits
