// The LCD, used on its side: 800 x 480. A picture is turned and enlarged by the PPA into one of three
// frame buffers, and shown from the next refresh on.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#define VIEW_W 800
#define VIEW_H 480

typedef struct { uint32_t frames; uint32_t min_us, max_us; int64_t last_us; } display_stats_t;

esp_err_t display_init(void);
void display_backlight(int percent);
// The buffer to draw in, not on show. Its own coordinates: portrait
uint16_t *display_back(void);
// Enlarge w x h pixels of a picture (RGB565, lines of stride pixels) to out_w x out_h at x, y of the
// view, into the back buffer. picture: aligned to 128 bytes
esp_err_t display_picture(const uint16_t *picture, int stride, int w, int h, int x, int y, int out_w, int out_h);
// Show the back buffer. Waits until the refresh before has taken the last one: this keeps the time
void display_flip(void);
// Fill part of the view with black, and lay a picture made by controls_draw over it: both into the back buffer
esp_err_t display_black(int x, int y, int w, int h);
esp_err_t display_overlay(const uint32_t *argb, int x, int y, int w, int h);
void display_set_pal(bool pal);             // refresh at 49.70 Hz instead of 59.92
void display_read(uint16_t *view);          // what is on show, upright: VIEW_W x VIEW_H
void display_get_stats(display_stats_t *s);
double display_nominal_hz(void);
