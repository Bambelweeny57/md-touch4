// The GT911 touch panel, polled. Points are in the view's coordinates: 800 x 480, on its side
#pragma once
#include "driver/i2c_master.h"
#include "esp_err.h"

#include "touch_point.h"

esp_err_t touch_init(i2c_master_bus_handle_t bus);
int touch_read(touch_point_t *points);      // how many fingers, or -1: nothing new
