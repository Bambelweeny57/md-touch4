// Runs the Mega Drive: the task on core 1, and those on core 0 that make its sound and show its picture
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

esp_err_t machine_init(void);
// A new game: a file from heap_caps_malloc, ours from now on. Says what is wrong, or NULL.
// save: where its battery memory is kept, or "". path: its file, or "". state: to go on from there, or NULL. Waits until it has begun
const char *machine_insert(uint8_t *file, size_t size, const char *save, const char *path, const uint8_t *state);
// The state of the game between two frames, and its file's path (300). false: no game, or none with a path
bool machine_state(uint8_t *to, char *path);
size_t machine_state_size(void);
uint32_t machine_games(void);                   // how many there have been, and frames
uint32_t machine_frames(void);
bool machine_waits(void);                       // it stands still, for the menu
void machine_reset(void);
void machine_pause(bool on);
void machine_set_pad(uint32_t buttons);         // PAD_ bits of md.h
void machine_save(void);                        // the battery memory to the card, if it has changed
const char *machine_speed(void);                // for the speed readout
// The last picture, MD_W wide, RGB565
const uint16_t *machine_picture(int *w, int *h);
