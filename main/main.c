// md-touch4 - a Mega Drive on the Waveshare ESP32-P4-WIFI6-Touch-LCD-4.3
#include "audio.h"
#include "battery.h"
#include "board.h"
#include "display.h"
#include "link.h"
#include "machine.h"
#include "ui.h"
#include "esp_log.h"

static const char *TAG = "main";

void app_main(void)
{
    ESP_ERROR_CHECK(display_init());
    const i2c_master_bus_config_t bus_cfg = {
        .i2c_port = 0, .sda_io_num = PIN_I2C_SDA, .scl_io_num = PIN_I2C_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT, .glitch_ignore_cnt = 7, .flags.enable_internal_pullup = true,
    };
    i2c_master_bus_handle_t bus;
    ESP_ERROR_CHECK(i2c_new_master_bus(&bus_cfg, &bus));
    if (audio_init(bus) != ESP_OK) ESP_LOGE(TAG, "no sound");
    if (battery_init() != ESP_OK) ESP_LOGE(TAG, "no battery voltage");
    ESP_ERROR_CHECK(ui_init(bus));
    ESP_ERROR_CHECK(machine_init());
    ui_start();
    if (link_init() != ESP_OK) ESP_LOGE(TAG, "no link to a PC");
}
