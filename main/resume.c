#include "resume.h"
#include "battery_level.h"
#include "machine.h"
#include "storage.h"
#include <fcntl.h>
#include <string.h>
#include <unistd.h>
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_rom_crc.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define MAGIC       0x3153444d          // "MDS1"
#define FRAMES      600                 // between two, while playing
#define FIRST       120                 // after a new game

// Two files in turn, as the power may go while one is written. They keep their size and place on the card, so the file system does not change
static const char *const files[2] = { STORAGE_ROOT "/resume-1.bin", STORAGE_ROOT "/resume-2.bin" };

typedef struct {
    uint32_t magic, crc, size, number;  // crc: of all that follows it
    uint8_t build[32];                  // the state only suits the firmware that made it
    uint32_t anyway;                    // resume_test: also on USB
    char path[300];
} header_t;
enum { HEAD = 512 };
static_assert(sizeof(header_t) <= HEAD);

static const char *TAG = "resume";
static uint8_t *buffer;                 // HEAD, then the state
static size_t size;                     // of both, whole sectors
static uint32_t number;
static volatile bool test;

static uint32_t crc_of(const uint8_t *b) { return esp_rom_crc32_le(0, b + 8, size - 8); }

static bool prepare(void)
{
    if (buffer) return true;
    size = (HEAD + machine_state_size() + 511) & ~511;
    buffer = heap_caps_aligned_calloc(128, 1, size, MALLOC_CAP_SPIRAM);
    return buffer;
}

static bool read_file(int i)
{
    const header_t *h = (header_t *)buffer;
    const int f = open(files[i], O_RDONLY);
    if (f < 0) return false;
    const bool all = read(f, buffer, size) == (ssize_t)size;
    close(f);
    return all && h->magic == MAGIC && h->size == size && !memcmp(h->build, esp_app_get_description()->app_elf_sha256, sizeof h->build) && h->crc == crc_of(buffer);
}

static bool write_file(int i, const void *data, size_t n)
{
    int f = open(files[i], O_WRONLY);
    if (f < 0) f = open(files[i], O_WRONLY | O_CREAT, 0666);
    if (f < 0) return false;
    const bool good = write(f, data, n) == (ssize_t)n;
    return !close(f) && good;
}

const char *resume_look(const uint8_t **state)
{
    if (!prepare()) return NULL;
    header_t *h = (header_t *)buffer;
    int newest = -1;
    for (int i = 0; i < 2; i++)
        if (read_file(i) && (newest < 0 || h->number > number)) { newest = i; number = h->number; }
    if (newest < 0 || (newest == 0 && !read_file(0))) return NULL;
    if (battery_level_usb() && !h->anyway) return NULL;
    static uint8_t nothing[HEAD];
    for (int i = 0; i < 2; i++) write_file(i, nothing, HEAD);       // first of all: if it goes wrong, then only once
    ESP_LOGI(TAG, "going on with %s, number %lu", h->path, (unsigned long)number);
    *state = buffer + HEAD;
    return h->path;
}

static void keep(bool anyway)
{
    header_t *h = (header_t *)buffer;
    const int64_t start = esp_timer_get_time();
    memset(buffer, 0, HEAD);
    machine_save();                     // the battery memory first, so that it is never older than the game
    if (!machine_state(buffer + HEAD, h->path)) return;
    const int64_t have = esp_timer_get_time();
    h->magic = MAGIC;
    h->size = size;
    h->number = ++number;
    h->anyway = anyway;
    memcpy(h->build, esp_app_get_description()->app_elf_sha256, sizeof h->build);
    h->crc = crc_of(buffer);
    const bool good = write_file(number & 1, buffer, size);
    ESP_LOGI(TAG, "number %lu %s: %d + %d ms", (unsigned long)number, good ? "kept" : "NOT kept", (int)(have - start) / 1000,
             (int)(esp_timer_get_time() - have) / 1000);
}

static void resume_task(void *arg)
{
    uint32_t game = machine_games(), at = machine_frames(), wait = FIRST;
    for (;; vTaskDelay(pdMS_TO_TICKS(100))) {
        if (test) {
            keep(true);
            esp_restart();
        }
        bool charging;
        const bool worth_it = battery_level_usb() && battery_level(&charging) >= 0;     // without a battery it just stops
        const uint32_t frames = machine_frames();
        if (game != machine_games()) {
            game = machine_games();
            at = frames;
            wait = FIRST;
        }
        if (!worth_it || frames == at || (frames - at < wait && !machine_waits())) continue;
        keep(false);
        at = machine_frames();
        if (machine_waits()) at = frames;       // it had stopped before
        wait = FRAMES;
    }
}

void resume_start(void)
{
    if (prepare()) xTaskCreatePinnedToCore(resume_task, "resume", 4096, NULL, 2, NULL, 0);
}

void resume_test(void) { test = true; }
