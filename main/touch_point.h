#pragma once
#include <stdint.h>
#define TOUCH_MAX 5
typedef struct { uint8_t id; int x, y; } touch_point_t;     // in the view: 800 x 480
