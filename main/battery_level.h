// From the battery's voltage, once a second, to a percentage and whether USB is plugged in. No ESP32 code
#pragma once
#include <stdbool.h>

void battery_level_begin(bool usb);     // is it plugged in at the start?
void battery_level_add(int mv);
int battery_level(bool *charging);      // percent, or -1: no battery, or -2: nothing measured yet
bool battery_level_usb(void);
