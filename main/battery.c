#include "battery.h"
#include "battery_level.h"
#include "board.h"
#include "display.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "battery";
static adc_oneshot_unit_handle_t adc;
static adc_cali_handle_t cali;
static adc_channel_t channel;
static int16_t history[BATTERY_HISTORY];
static volatile unsigned measured;

static int microvolts(int readings)         // of the battery; -1: no reading
{
    int64_t sum = 0;
    for (int i = 0; i < readings; i++) {
        int raw, mv;
        if (!cali || adc_oneshot_read(adc, channel, &raw) != ESP_OK || adc_cali_raw_to_voltage(cali, raw, &mv) != ESP_OK) return -1;
        sum += mv;
    }
    return sum * 3000 / readings;           // 200k and 100k
}

// On USB the board does not draw on the battery, so its voltage does not mind the backlight. Measured: 26 mV on the battery, under 1 on USB
static bool on_usb(void)
{
    int drop = 0;
    for (int i = 0; i < 4; i++) {
        display_backlight(i & 1 ? 100 : 0);
        vTaskDelay(pdMS_TO_TICKS(20));
        drop += i & 1 ? -microvolts(300) : microvolts(300);
    }
    display_backlight(0);
    ESP_LOGI(TAG, "%d mV; the backlight takes off %d uV", microvolts(64) / 1000, drop / 2);
    return drop / 2 < 8000;
}

esp_err_t battery_init(void)
{
    adc_unit_t unit;
    ESP_RETURN_ON_ERROR(adc_oneshot_io_to_channel(PIN_BATTERY, &unit, &channel), TAG, "pin");
    const adc_oneshot_unit_init_cfg_t cfg = { .unit_id = unit };
    ESP_RETURN_ON_ERROR(adc_oneshot_new_unit(&cfg, &adc), TAG, "ADC");
    const adc_oneshot_chan_cfg_t chan = { .atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_DEFAULT };
    ESP_RETURN_ON_ERROR(adc_oneshot_config_channel(adc, channel, &chan), TAG, "channel");
    const adc_cali_curve_fitting_config_t fit = { .unit_id = unit, .chan = channel, .atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_DEFAULT };
    ESP_RETURN_ON_ERROR(adc_cali_create_scheme_curve_fitting(&fit, &cali), TAG, "calibration");
    battery_level_begin(on_usb());
    return ESP_OK;
}

void battery_measure(void)
{
    const int uv = microvolts(64), mv = uv / 1000;
    if (uv < 0) return;
    battery_level_add(mv);
    history[measured++ % BATTERY_HISTORY] = battery_level_usb() ? -mv : mv;
}

int battery_history(int16_t *to)
{
    const unsigned end = measured, n = end < BATTERY_HISTORY ? end : BATTERY_HISTORY;
    for (unsigned i = 0; i < n; i++) to[i] = history[(end - n + i) % BATTERY_HISTORY];
    return n;
}
