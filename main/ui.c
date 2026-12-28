#include "ui.h"
#include "audio.h"
#include "battery.h"
#include "battery_level.h"
#include "buttons.h"
#include "controls.h"
#include "display.h"
#include "machine.h"
#include "md.h"
#include "menu.h"
#include "resume.h"
#include "settings.h"
#include "storage.h"
#include "touch.h"
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define POLL_MS         5
#define SETTINGS_FILE   STORAGE_ROOT "/md-touch4.cfg"
#define GAMES_FOLDER    STORAGE_ROOT "/games"
#define GAME_LIMIT      (10 << 20)
#define ALIGN           128                     // of pictures for the PPA: a cache line
#define ROUND(n)        (((n) + ALIGN - 1) & ~(ALIGN - 1))
#define READOUT_W       360
#define READOUT_H       28

extern const uint8_t font_bin[] asm("_binary_font_bin_start"), logo_bin[] asm("_binary_logo_bin_start");

static const char *TAG = "ui";
static menu_t menu;
static uint32_t *parts[CONTROLS_PARTS][2];       // two of each: one is shown while the other is drawn
static volatile uint8_t part_on[CONTROLS_PARTS];
static volatile bool controls_shown;
static uint16_t *readout;
static touch_point_t tap;
static volatile int tap_polls, press_polls;
static volatile uint32_t press_buttons;
static const char *volatile wanted;             // from ui_load, and what came of it
static const char *volatile wanted_problem;
static volatile bool close_menu;
static bool real_pad;                           // played with real buttons: no controls over the picture
static unsigned saved;                          // settings_changes() when the settings were as on the card

// ---- Showing. In the show task

void ui_compose(const uint16_t *picture, int stride, int w, int h)
{
    const menu_view_t view = menu.view;
    if (view > MENU_BAR) {
        display_picture(menu.page.px, MENU_W, MENU_W, MENU_PAGE_H, 0, 0, VIEW_W, VIEW_H);
        return;
    }
    const int top = (VIEW_H - 2 * h) / 2;
    display_black(0, 0, 80, VIEW_H);
    display_black(720, 0, 80, VIEW_H);
    if (top > 0) {
        display_black(80, 0, 640, top);
        display_black(80, VIEW_H - top, 640, top);
    }
    display_picture(picture, stride, w, h, 80, top, 640, 2 * h);
    if (setting(SET_SPEED)) display_picture(readout, READOUT_W, READOUT_W, READOUT_H, 220, VIEW_H - READOUT_H, READOUT_W, READOUT_H);
    if (controls_shown)
        for (int i = 0; i < CONTROLS_PARTS; i++) {
            const rect_t r = controls_rect(i);
            display_overlay(parts[i][part_on[i]], r.x, r.y, r.w, r.h);
        }
    if (view == MENU_BAR) display_picture(menu.bar.px, MENU_W, MENU_W, MENU_BAR_H, 0, 0, VIEW_W, MENU_BAR_H);
}

static void draw_controls(uint32_t buttons, bool all)
{
    static const uint32_t bits[CONTROLS_PARTS] = { PAD_UP | PAD_DOWN | PAD_LEFT | PAD_RIGHT,
                                                   PAD_A | PAD_B | PAD_C | PAD_X | PAD_Y | PAD_Z, PAD_START };
    static uint32_t drawn;
    for (int i = 0; i < CONTROLS_PARTS; i++)
        if (all || (drawn ^ buttons) & bits[i]) {
            controls_draw(i, buttons, setting(SET_BUTTONS), setting(SET_CONTROLS_LOOK), parts[i][part_on[i] ^ 1]);
            part_on[i] ^= 1;
        }
    drawn = buttons;
}

// ---- Settings and the card

static void use_settings(void)
{
    static const uint8_t light[4] = { 15, 40, 70, 100 };
    static int volume = -1, brightness = -1;
    if (volume != setting(SET_VOLUME)) audio_set_volume(volume = setting(SET_VOLUME));
    if (brightness != setting(SET_BRIGHTNESS)) display_backlight(light[brightness = setting(SET_BRIGHTNESS)]);
    controls_shown = setting(SET_CONTROLS) && !real_pad;
    draw_controls(0, true);
}

static const char *check_card(void)
{
    bool fresh;
    const char *problem = storage_ready(&fresh);
    if (fresh) {
        settings_load(SETTINGS_FILE);
        use_settings();
        saved = settings_changes();
    }
    menu.no_card = problem;
    return problem;
}

static void save_settings(void)
{
    if (saved == settings_changes()) return;
    if (settings_save(SETTINGS_FILE)) saved = settings_changes();
    else ESP_LOGW(TAG, "settings not saved");
}

static const char *load(const char *path, const uint8_t *state)      // state: to go on from, or NULL
{
    const int64_t start = esp_timer_get_time();
    const int f = open(path, O_RDONLY);
    if (f < 0) return "Cannot read that file";
    struct stat st;
    const char *problem = "Cannot read that file";
    uint8_t *file = NULL;
    if (fstat(f, &st) == 0 && st.st_size > GAME_LIMIT) {
        problem = "That file is too big";
    } else if ((file = heap_caps_aligned_alloc(ALIGN, st.st_size + 4, MALLOC_CAP_SPIRAM)) && read(f, file, st.st_size) == st.st_size) {
        char save[300];
        const char *dot = strrchr(path, '.');
        snprintf(save, sizeof save, "%.*s.srm", dot ? (int)(dot - path) : (int)strlen(path), path);
        problem = machine_insert(file, st.st_size, save, path, state);
        file = NULL;                            // it is not ours any more
    }
    free(file);
    close(f);
    ESP_LOGI(TAG, "%s: %s, %d ms", path, problem ? problem : "loaded", (int)((esp_timer_get_time() - start) / 1000));
    return problem;
}

const char *ui_load(const char *path)
{
    wanted = path;
    while (wanted) vTaskDelay(1);
    return wanted_problem;
}

static void load_chosen(void)
{
    char path[512];
    const char *problem = "That name is too long";
    if (menu_path(&menu, path, sizeof path)) problem = load(path, NULL);
    menu_loaded(&menu, problem);
}

static void draw_readout(void)
{
    static int polls;
    if (!setting(SET_SPEED) || polls++ % 200) return;
    gfx_t g = { readout, READOUT_W, READOUT_H };
    gfx_fill(&g, (rect_t){ 0, 0, READOUT_W, READOUT_H }, 0);
    gfx_text(&g, (rect_t){ 0, 0, READOUT_W, READOUT_H }, FONT_SMALL, ALIGN_CENTRE, 0xffffff, machine_speed());
}

static void see_battery(void)
{
    static int polls;
    if (polls++ % (1000 / POLL_MS)) return;
    bool charging;
    battery_measure();
    const int percent = battery_level(&charging);
    menu_battery(&menu, percent, charging);
}

// ---- The task

static void act(menu_action_t action)       // what the menu wants done
{
    if (action == MENU_RESET) machine_reset();
    if (action == MENU_OPEN_GAMES) menu_games(&menu, STORAGE_ROOT, GAMES_FOLDER, check_card());
    if (action == MENU_LOAD) load_chosen();
    if (menu.view == MENU_CLOSED) save_settings();
    machine_pause(menu_pauses(&menu));
}

// Real buttons go to the menu while it is open, else to the game. Returns those for the game
static uint32_t use_buttons(uint32_t down)
{
    static const struct { uint32_t bits; menu_key_t key; } keys[] = {
        { BUTTON_MENU, MENU_KEY_MENU }, { PAD_UP, MENU_KEY_UP }, { PAD_DOWN, MENU_KEY_DOWN }, { PAD_LEFT, MENU_KEY_LEFT },
        { PAD_RIGHT, MENU_KEY_RIGHT }, { PAD_A | PAD_C | PAD_START, MENU_KEY_OK }, { PAD_B, MENU_KEY_BACK },
    };
    static const uint32_t cross = PAD_UP | PAD_DOWN | PAD_LEFT | PAD_RIGHT;
    static uint32_t before, kept;           // kept from the game until let go: they were for the menu
    static int held;
    uint32_t fresh = down & ~before;
    held = down & cross && down == before ? held + 1 : 0;
    before = down;
    if (held == 400 / POLL_MS) {            // the cross repeats
        fresh = down & cross;
        held -= 90 / POLL_MS;
    }
    if (fresh && !real_pad) {
        real_pad = true;
        controls_shown = false;
    }
    if (menu.view != MENU_CLOSED || fresh & BUTTON_MENU) {
        kept |= down;
        for (int i = 0; i < (int)(sizeof keys / sizeof *keys); i++)
            if (fresh & keys[i].bits) {
                act(menu_key(&menu, keys[i].key));
                break;
            }
    }
    kept &= down;
    return down & ~kept & ~BUTTON_MENU;
}

static void ui_task(void *arg)
{
    enum { NOBODY, TO_MENU, TO_PAD } touch = NOBODY;    // who has the fingers, until all are up
    unsigned changes = settings_changes();
    uint32_t buttons = 0;
    int save_polls = 0;
    for (;;) {
        touch_point_t points[TOUCH_MAX];
        int n = touch_read(points);
        if (tap_polls > 0) {
            points[0] = tap;
            n = --tap_polls ? 1 : 0;
        }
        const bool six = setting(SET_BUTTONS);
        if (n > 0 && real_pad) {                // a finger: the controls come back
            real_pad = false;
            controls_shown = setting(SET_CONTROLS);
        }
        if (n > 0 && touch == NOBODY)
            touch = menu.view == MENU_CLOSED && controls_shown && controls_want(&points[0], six) ? TO_PAD : TO_MENU;
        if (n >= 0 && touch == TO_PAD) {
            buttons = controls_buttons(points, n, six);
            draw_controls(buttons, false);
        } else if (n >= 0 && touch == TO_MENU) {
            act(menu_update(&menu, points, n));
        }
        if (n == 0) touch = NOBODY;
        uint32_t from_pc = 0;
        if (press_polls > 0) { press_polls--; from_pc = press_buttons; }
        machine_set_pad(buttons | use_buttons(buttons_read() | from_pc));
        if (wanted) {
            wanted_problem = files_kind_of(wanted) == FILE_GAME ? load(wanted, NULL) : "not a game";
            close_menu |= !wanted_problem;
            wanted = NULL;
        }
        if (close_menu) {
            close_menu = false;
            menu.view = MENU_CLOSED;
            machine_pause(false);
        }
        if (changes != settings_changes()) {
            changes = settings_changes();
            use_settings();
        }
        if (++save_polls == 3000 / POLL_MS) {
            save_polls = 0;
            machine_save();
        }
        draw_readout();
        see_battery();
        vTaskDelay(pdMS_TO_TICKS(POLL_MS));
    }
}

void ui_close_menu(void) { close_menu = true; }

void ui_tap(int x, int y, int ms)
{
    tap = (touch_point_t){ .id = 0, .x = x, .y = y };
    tap_polls = ms / POLL_MS + 1;
}

void ui_press(uint32_t b, int ms)
{
    press_buttons = b;
    press_polls = ms / POLL_MS + 1;
}

static void *psram(size_t n) { return heap_caps_aligned_calloc(ALIGN, 1, ROUND(n), MALLOC_CAP_SPIRAM); }

esp_err_t ui_init(i2c_master_bus_handle_t bus)
{
    settings_defaults();
    buttons_init();
    gfx_init(font_bin, logo_bin);
    if (touch_init(bus) != ESP_OK) ESP_LOGE(TAG, "no touch");
    uint16_t *bar = psram(MENU_W * MENU_BAR_H * 2), *page = psram(MENU_W * MENU_PAGE_H * 2);
    files_t *files = psram(sizeof *files);
    readout = psram(READOUT_W * READOUT_H * 2);
    ESP_RETURN_ON_FALSE(bar && page && files && readout, ESP_ERR_NO_MEM, TAG, "no PSRAM");
    for (int i = 0; i < CONTROLS_PARTS; i++)
        for (int k = 0; k < 2; k++) {
            const rect_t r = controls_rect(i);
            ESP_RETURN_ON_FALSE(parts[i][k] = psram(r.w * r.h * 4), ESP_ERR_NO_MEM, TAG, "no PSRAM");
        }
    menu_init(&menu, bar, page, files);
    use_settings();
    return ESP_OK;
}

void ui_start(void)
{
    // Nothing to play yet: begin with the list of games
    menu_games(&menu, STORAGE_ROOT, GAMES_FOLDER, check_card());
    const uint8_t *state;
    const char *path = menu.no_card ? NULL : resume_look(&state);
    if (path && !load(path, state)) menu.view = MENU_CLOSED;
    machine_pause(menu_pauses(&menu));
    resume_start();
    xTaskCreatePinnedToCore(ui_task, "ui", 8192, NULL, 4, NULL, 0);
}
