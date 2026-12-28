// The pad on the screen: which buttons the fingers are on, and how it looks. No ESP32 code.
#pragma once
#include <stdbool.h>
#include "gfx.h"
#include "touch_point.h"

enum { CONTROLS_LEFT, CONTROLS_RIGHT, CONTROLS_START, CONTROLS_PARTS };     // pictures laid over the view
rect_t controls_rect(int part);
// Draws one of them for these buttons (PAD_ bits of md.h): 0xaarrggbb, turned as the LCD
// is: view x, y of the part is at line x, column h - 1 - y. strength: 0 to 2
void controls_draw(int part, uint32_t buttons, bool six, int strength, uint32_t *argb);
uint32_t controls_buttons(const touch_point_t *points, int n, bool six);
bool controls_want(const touch_point_t *p, bool six);       // is it for the pad, or for the menu
