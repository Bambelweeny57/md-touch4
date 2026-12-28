// Drawing for the menus, into RGB565 pictures in memory. No ESP32 code.
#pragma once
#include <stdint.h>

// Colours are 0xrrggbb
typedef uint32_t colour_t;
typedef struct { uint16_t *px; int w, h; } gfx_t;
typedef struct { int x, y, w, h; } rect_t;

typedef enum { FONT_SMALL, FONT_BIG, FONT_ICONS } font_t;
typedef enum { ALIGN_LEFT, ALIGN_CENTRE, ALIGN_RIGHT } align_t;
// Characters besides ASCII, for use in strings
#define CH_LEFT     "\x01"
#define CH_RIGHT    "\x02"
#define CH_UP       "\x03"
#define CH_DOWN     "\x04"
#define CH_TICK     "\x05"
#define CH_CROSS    "\x06"
#define CH_COPY     "\x7f"

// Icons: characters of FONT_ICONS
#define ICON_TAPE       "\x01"
#define ICON_KEYBOARD   "\x02"
#define ICON_JOYSTICK   "\x03"
#define ICON_GEAR       "\x04"
#define ICON_RESET      "\x05"
#define ICON_SPEAKER    "\x06"
#define ICON_SUN        "\x07"
#define ICON_GAUGE      "\x08"
#define ICON_TICK       "\x09"
#define ICON_LEFT       "\x0a"
#define ICON_RIGHT      "\x0b"
#define ICON_FOLDER     "\x0c"
#define ICON_PLAY       "\x0d"
#define ICON_UP         "\x0e"
#define ICON_DOWN       "\x0f"
#define ICON_CHIP       "\x10"
#define ICON_NOTES      "\x11"
#define ICON_REPEAT     "\x12"
#define ICON_BOLT       "\x13"
#define ICON_USB        "\x14"

void gfx_init(const uint8_t *font_bin, const uint8_t *logo_bin);    // main/font.bin, logo.bin (tools/font.py, logo.py)
void gfx_fill(gfx_t *g, rect_t r, colour_t colour);
// The part inside r of a gradient that goes from top to bottom over the lines y to y + h
void gfx_gradient(gfx_t *g, rect_t r, int y, int h, colour_t top, colour_t bottom);
// "Glass": rounded, light falling on the upper part (shine to shine_end), the lower part going from
// body to bottom, and a thin rim: rim_strength of 16 of rim. ink: for text on it
typedef struct { colour_t shine, shine_end, body, bottom, rim; int rim_strength; colour_t ink; } glass_t;
void gfx_glass(gfx_t *g, rect_t r, int radius, const glass_t *look);
// The part inside r of glass that goes over the lines y to y + h: no corners, no rim
void gfx_glass_inside(gfx_t *g, rect_t r, int y, int h, const glass_t *look);
// MEGA DRIVE (0) or GENESIS (1), drawn by tools/logo.py
#define LOGO_W 100
#define LOGO_H 56
void gfx_logo(gfx_t *g, int x, int y, int which);
int gfx_text_width(font_t font, const char *s);
// One line inside r, centred up and down; what does not fit is cut off with "..."
void gfx_text(gfx_t *g, rect_t r, font_t font, align_t align, colour_t colour, const char *s);
static inline int in_rect(rect_t r, int x, int y) { return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h; }
