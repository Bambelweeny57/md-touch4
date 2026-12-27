// The touch screen: the pad and the menu, and what is laid over the picture
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "driver/i2c_master.h"
#include "esp_err.h"

esp_err_t ui_init(i2c_master_bus_handle_t bus);         // after display_init
void ui_start(void);                                    // after machine_init
void ui_compose(const uint16_t *picture, int stride, int w, int h);     // all of the view, into the back buffer
const char *ui_load(const char *path);                  // a game from the card. What is wrong, or NULL
void ui_close_menu(void);
void ui_tap(int x, int y, int ms);                      // as if a finger touched there
void ui_press(uint32_t buttons, int ms);                // PAD_ bits, BUTTON_MENU: as if real buttons were pressed
