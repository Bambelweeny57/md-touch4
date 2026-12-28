// The battery. This board has no gauge, only the battery's voltage on a pin, and nothing that says whether it is on USB or charging:
// both are worked out from the voltage (battery_level.h). The PWR button is not wired to the processor: a chip of its own switches the board
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

esp_err_t battery_init(void);               // after display_init, with nothing to see yet: it tries the backlight
void battery_measure(void);                 // once a second
#define BATTERY_HISTORY 1200
int battery_history(int16_t *to);           // the last ones, oldest first, in mV, negative when thought to be on USB. How many
