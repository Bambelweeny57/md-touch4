#include "machine.h"
#include "audio.h"
#include "display.h"
#include "md.h"
#include "settings.h"
#include "ui.h"
#include <stdio.h>
#include <string.h>
#include "esp_attr.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#define PICTURES 2
#define SRAM_SIZE 0x10000

static const char *TAG = "machine";
typedef struct { uint16_t *px; int w, h; } picture_t;
static picture_t pictures[PICTURES];
static volatile int shown;              // the picture on show
static SemaphoreHandle_t picture_ready, picture_free, sound_go, sound_done, taken;
static volatile bool paused, asleep, reset, running;
static volatile uint32_t pad, pad_since;
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static char speed[48];

static struct { uint8_t *file; size_t size; char save[300], path[300]; const uint8_t *state; volatile bool there; } next;
static char save_path[300], game_path[300];
static SemaphoreHandle_t saving;
static volatile uint32_t games, frames_run;

// machine_state: the machine task and the sound task each keep their part, of the end of the same frame
static uint8_t *state_to;
static char *state_path;
static size_t main_size, sound_size;       // the sound's part comes last
static volatile bool state_wanted, state_now, state_sound;
static SemaphoreHandle_t state_done;
static uint8_t *old_file;

static volatile uint32_t sound_us, show_us;     // for the log

// ---- Core 0: sound and picture

static void sound_wait(void) { xSemaphoreTake(sound_done, portMAX_DELAY); }
static void sound_start(void)           // core 1, at the end of a frame, when that before has been played
{
    if (state_wanted) {
        state_wanted = false;
        state_now = state_sound = true;
    }
    xSemaphoreGive(sound_go);
}

static void sound_task(void *arg)
{
    static int16_t samples[2 * SOUND_MAX];
    for (;;) {
        xSemaphoreTake(sound_go, portMAX_DELAY);
        const int64_t t = esp_timer_get_time();
        const int n = sound_play(samples);
        sound_us += esp_timer_get_time() - t;
        if (state_sound) {
            state_sound = false;
            md_sound_state_save(state_to + main_size);
            xSemaphoreGive(state_done);
        }
        xSemaphoreGive(sound_done);
        audio_write(samples, n);
    }
}

static void show_task(void *arg)
{
    for (;;) {
        // While the game waits there are no new pictures: show the menu over the last one
        const bool new = xSemaphoreTake(picture_ready, pdMS_TO_TICKS(asleep || !running ? 5 : 100)) == pdTRUE;
        if (new) {
            shown = (shown + 1) % PICTURES;
            xSemaphoreGive(picture_free);       // the one before: the next frame can be drawn in it meanwhile
        }
        const picture_t *p = &pictures[shown];
        const int64_t t = esp_timer_get_time();
        ui_compose(p->px, MD_W, p->w, p->h);
        show_us += esp_timer_get_time() - t;
        display_flip();                         // this keeps the time
    }
}

// ---- Core 1: the Mega Drive

static void load_save(void)
{
    memset(md.sram, 0xff, SRAM_SIZE);
    FILE *f = save_path[0] ? fopen(save_path, "rb") : NULL;
    if (!f) return;
    const size_t n = fread(md.sram, 1, SRAM_SIZE, f);
    fclose(f);
    ESP_LOGI(TAG, "%s: %u bytes", save_path, (unsigned)n);
}

void machine_save(void)
{
    if (!running || !md.sram_dirty || !save_path[0]) return;
    xSemaphoreTake(saving, portMAX_DELAY);
    md.sram_dirty = false;
    FILE *f = fopen(save_path, "r+b");          // in place: if the power goes now, the file is still there
    if (!f) f = fopen(save_path, "wb");
    const bool good = f && fwrite(md.sram, 1, SRAM_SIZE, f) == SRAM_SIZE;
    if (f) fclose(f);
    ESP_LOGI(TAG, "%s %s", save_path, good ? "saved" : "NOT saved");
    xSemaphoreGive(saving);
}

static void change_game(void)
{
    machine_save();
    sound_wait();                       // the chips are not to be played meanwhile
    strcpy(save_path, next.save);
    strcpy(game_path, next.path);
    load_save();
    md_insert((uint16_t *)next.file, next.size, setting(SET_REGION));
    if (next.state) {
        md_state_load(next.state);
        md_sound_state_load(next.state + main_size);
    }
    xSemaphoreGive(sound_done);
    display_set_pal(md.pal);
    md_sound_rate_set(display_nominal_hz(), AUDIO_RATE);
    free(old_file);
    old_file = next.file;
    running = true;
    games++;
    next.there = false;
    char name[49];
    md_game_name(name);
    ESP_LOGI(TAG, "%s, %u KB, %s%s", name, (unsigned)next.size / 1024, md.pal ? "PAL" : "NTSC", md.sram_from < md.sram_to ? ", saves" : "");
    xSemaphoreGive(taken);
}

static void keep_state(void)
{
    md_state_save(state_to);
    strcpy(state_path, game_path);
    xSemaphoreGive(state_done);
}

static void machine_task(void *arg)
{
    display_stats_t was, now;
    display_get_stats(&was);
    uint32_t total = 0, longest = 0, frames = 0;
    int at = 1;                         // the picture to draw in: the one not on show
    for (;;) {
        if (next.there) {
            audio_pause();
            change_game();
        }
        if (paused || !running) {
            asleep = true;
            audio_pause();
            if (running && state_wanted) {
                state_wanted = false;
                sound_wait();
                keep_state();
                md_sound_state_save(state_to + main_size);
                xSemaphoreGive(sound_done);
                xSemaphoreGive(state_done);
            }
            vTaskDelay(pdMS_TO_TICKS(5));
            frames = total = longest = 0;
            display_get_stats(&was);
            continue;
        }
        asleep = false;
        if (reset) {
            reset = false;
            md_reset();
        }
        portENTER_CRITICAL(&lock);
        md.pad[0] = pad | pad_since;    // also what was only touched between two frames
        pad_since = 0;
        portEXIT_CRITICAL(&lock);
        if (md.six[0] != setting(SET_BUTTONS)) md.six[0] = setting(SET_BUTTONS);

        xSemaphoreTake(picture_free, portMAX_DELAY);
        const int64_t t = esp_timer_get_time();
        md_frame(pictures[at].px);
        frames_run++;
        if (state_now) {
            state_now = false;
            keep_state();
        }
        const uint32_t us = esp_timer_get_time() - t;
        pictures[at].w = md.width;
        pictures[at].h = md.height;
        at = (at + 1) % PICTURES;
        xSemaphoreGive(picture_ready);

        total += us;
        if (us > longest) longest = us;
        if (++frames == 300) {
            display_get_stats(&now);
            const uint32_t lcd = now.frames - was.frames;
            const double hz = lcd * 1e6 / (double)(now.last_us - was.last_us);
            snprintf(speed, sizeof speed, "%.2f Hz, CPU %d%%, sound %d%%", hz * frames / lcd, (int)(total / frames * hz / 1e4),
                     (int)(sound_us / frames * hz / 1e4));
            ESP_LOGI(TAG, "LCD %.3f Hz; game %lu us a frame, longest %lu, %ld late; sound %lu us, picture %lu us; %lu sound gaps",
                     hz, (unsigned long)(total / frames), (unsigned long)longest, (long)(lcd - frames),
                     (unsigned long)(sound_us / frames), (unsigned long)(show_us / lcd), (unsigned long)audio_gaps());
            was = now;
            total = longest = frames = sound_us = show_us = 0;
        }
    }
}

// ---- From the others

const char *machine_insert(uint8_t *file, size_t size, const char *save, const char *path, const uint8_t *state)
{
    size = md_prepare_rom(file, size);
    if (!size) {
        free(file);
        return "That is not a Mega Drive game";
    }
    next.file = file;
    next.size = size;
    snprintf(next.save, sizeof next.save, "%s", save);
    snprintf(next.path, sizeof next.path, "%s", strlen(path) < sizeof next.path ? path : "");
    next.state = state;
    xSemaphoreTake(taken, 0);
    next.there = true;
    xSemaphoreTake(taken, pdMS_TO_TICKS(2000));
    return NULL;
}

size_t machine_state_size(void) { return main_size + sound_size; }
uint32_t machine_games(void) { return games; }
uint32_t machine_frames(void) { return frames_run; }
bool machine_waits(void) { return asleep; }

bool machine_state(uint8_t *to, char *path)
{
    if (!running || !game_path[0]) return false;
    state_to = to;
    state_path = path;
    state_wanted = true;
    xSemaphoreTake(state_done, portMAX_DELAY);
    xSemaphoreTake(state_done, portMAX_DELAY);
    return path[0];
}

void machine_reset(void) { reset = true; }
void machine_pause(bool on) { paused = on; }
const char *machine_speed(void) { return speed; }

void machine_set_pad(uint32_t buttons)
{
    portENTER_CRITICAL(&lock);
    pad = buttons;
    pad_since |= buttons;
    portEXIT_CRITICAL(&lock);
}

const uint16_t *machine_picture(int *w, int *h)
{
    const picture_t *p = &pictures[shown];
    *w = p->w;
    *h = p->h;
    return p->px;
}

esp_err_t machine_init(void)
{
    enum { QUICK = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT };
    const md_memory_t m = {
        heap_caps_aligned_calloc(16, 1, 0x10000, QUICK), heap_caps_aligned_calloc(16, 1, 0x10000, QUICK),
        heap_caps_aligned_calloc(16, 1, 0x2000, QUICK), heap_caps_malloc(SRAM_SIZE, MALLOC_CAP_SPIRAM),
    };
    ESP_RETURN_ON_FALSE(m.ram && m.vram && m.zram && m.sram, ESP_ERR_NO_MEM, TAG, "memory");
    for (int i = 0; i < PICTURES; i++) {
        pictures[i] = (picture_t){ heap_caps_aligned_calloc(128, 1, MD_W * MD_H * 2, MALLOC_CAP_SPIRAM), MD_W, 224 };
        ESP_RETURN_ON_FALSE(pictures[i].px, ESP_ERR_NO_MEM, TAG, "pictures");
    }
    picture_ready = xSemaphoreCreateCounting(PICTURES, 0);
    picture_free = xSemaphoreCreateCounting(PICTURES, PICTURES - 1);    // one is on show
    sound_go = xSemaphoreCreateBinary();
    sound_done = xSemaphoreCreateBinary();
    taken = xSemaphoreCreateBinary();
    saving = xSemaphoreCreateMutex();
    state_done = xSemaphoreCreateCounting(2, 0);
    xSemaphoreGive(sound_done);
    md_init(&m);
    main_size = md_state_save(NULL);
    sound_size = md_sound_state_save(NULL);
    sound_set_player(sound_wait, sound_start);
    ESP_LOGI(TAG, "internal RAM left: %u, largest %u", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
    // The show task mostly waits for the PPA, but has to let the next frame begin at once
    xTaskCreatePinnedToCore(sound_task, "sound", 4096, NULL, 6, NULL, 0);
    xTaskCreatePinnedToCore(show_task, "show", 4096, NULL, 7, NULL, 0);
    xTaskCreatePinnedToCore(machine_task, "machine", 8192, NULL, 5, NULL, 1);
    return ESP_OK;
}
