#include "display.h"
#include "board.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "driver/ppa.h"
#include "esp_attr.h"
#include "esp_check.h"
#include "esp_lcd_mipi_dsi.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_ldo_regulator.h"
#include "esp_timer.h"
#include "hal/mipi_dsi_brg_ll.h"
#include "hal/mipi_dsi_host_ll.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

// 589 x 850 at 30 MHz: 59.9221 Hz. A Mega Drive (NTSC) makes 59.9227
#define PIXEL_MHZ   30
#define H_SYNC      12
#define H_BACK      42
#define H_FRONT     55
#define V_SYNC      8
#define V_BACK      2
#define V_FRONT     40
#define V_FRONT_PAL 215          // 589 x 1025: 49.692 Hz, for 49.701
#define BUFFERS     3
#define FB_BYTES    (LCD_W * LCD_H * 2)

static const char *TAG = "display";
static esp_lcd_panel_handle_t panel;
static ppa_client_handle_t ppa, ppa_blend, ppa_fill;
static bool pal;
static uint16_t *fb[BUFFERS];
static int back = 1;
static SemaphoreHandle_t refreshed;
static volatile display_stats_t stats;

// The panel's own settings (voltages, gamma, gate timing), from Waveshare's demo: command, length, data
static const uint8_t panel_setup[] = {
    0xff, 5, 0x77, 0x01, 0x00, 0x00, 0x00,
    0x36, 1, 0x00,
    0x3a, 1, 0x55,                              // RGB565
    0xff, 5, 0x77, 0x01, 0x00, 0x00, 0x13,
    0xef, 1, 0x08,
    0xff, 5, 0x77, 0x01, 0x00, 0x00, 0x10,
    0xc0, 2, 0x63, 0x00,
    0xc1, 2, 0x0d, 0x02,
    0xc2, 2, 0x17, 0x08,
    0xcc, 1, 0x10,
    0xb0, 16, 0x40, 0xc9, 0x94, 0x0e, 0x10, 0x05, 0x0b, 0x09, 0x08, 0x26, 0x04, 0x52, 0x10, 0x69, 0x6b, 0x69,
    0xb1, 16, 0x40, 0xd2, 0x98, 0x0c, 0x92, 0x07, 0x09, 0x08, 0x07, 0x25, 0x02, 0x0e, 0x0c, 0x6e, 0x78, 0x55,
    0xff, 5, 0x77, 0x01, 0x00, 0x00, 0x11,
    0xb0, 1, 0x5d, 0xb1, 1, 0x4e, 0xb2, 1, 0x87, 0xb3, 1, 0x80, 0xb5, 1, 0x4e, 0xb7, 1, 0x85, 0xb8, 1, 0x21,
    0xb9, 2, 0x10, 0x1f,
    0xbb, 1, 0x03, 0xbc, 1, 0x00, 0xc1, 1, 0x78, 0xc2, 1, 0x78, 0xd0, 1, 0x88,
    0xe0, 3, 0x00, 0x3a, 0x02,
    0xe1, 11, 0x04, 0xa0, 0x00, 0xa0, 0x05, 0xa0, 0x00, 0xa0, 0x00, 0x40, 0x40,
    0xe2, 13, 0x30, 0x00, 0x40, 0x40, 0x32, 0xa0, 0x00, 0xa0, 0x00, 0xa0, 0x00, 0xa0, 0x00,
    0xe3, 4, 0x00, 0x00, 0x33, 0x33,
    0xe4, 2, 0x44, 0x44,
    0xe5, 16, 0x09, 0x2e, 0xa0, 0xa0, 0x0b, 0x30, 0xa0, 0xa0, 0x05, 0x2a, 0xa0, 0xa0, 0x07, 0x2c, 0xa0, 0xa0,
    0xe6, 4, 0x00, 0x00, 0x33, 0x33,
    0xe7, 2, 0x44, 0x44,
    0xe8, 16, 0x08, 0x2d, 0xa0, 0xa0, 0x0a, 0x2f, 0xa0, 0xa0, 0x04, 0x29, 0xa0, 0xa0, 0x06, 0x2b, 0xa0, 0xa0,
    0xeb, 7, 0x00, 0x00, 0x4e, 0x4e, 0x00, 0x00, 0x00,
    0xec, 2, 0x08, 0x01,
    0xed, 16, 0xb0, 0x2b, 0x98, 0xa4, 0x56, 0x7f, 0xff, 0xff, 0xff, 0xff, 0xf7, 0x65, 0x4a, 0x89, 0xb2, 0x0b,
    0xef, 6, 0x08, 0x08, 0x08, 0x45, 0x3f, 0x54,
    0xff, 5, 0x77, 0x01, 0x00, 0x00, 0x00,
};

static bool IRAM_ATTR on_vsync(esp_lcd_panel_handle_t p, esp_lcd_dpi_panel_event_data_t *e, void *ctx)
{
    const int64_t now = esp_timer_get_time();
    const uint32_t us = now - stats.last_us;
    if (stats.frames && us < stats.min_us) stats.min_us = us;
    if (stats.frames && us > stats.max_us) stats.max_us = us;
    stats.last_us = now;
    stats.frames++;
    BaseType_t woken = pdFALSE;
    xSemaphoreGiveFromISR(refreshed, &woken);
    return woken;
}

double display_nominal_hz(void)
{
    return PIXEL_MHZ * 1e6 / ((LCD_W + H_SYNC + H_BACK + H_FRONT) * (LCD_H + V_SYNC + V_BACK + (pal ? V_FRONT_PAL : V_FRONT)));
}

void display_get_stats(display_stats_t *s)
{
    *s = stats;
    stats.min_us = UINT32_MAX;
    stats.max_us = 0;
}

void display_backlight(int percent)
{
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, 1023 * percent / 100);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}

static esp_err_t backlight_init(void)
{
    const ledc_timer_config_t timer = {
        .speed_mode = LEDC_LOW_SPEED_MODE, .duty_resolution = LEDC_TIMER_10_BIT,
        .timer_num = LEDC_TIMER_0, .freq_hz = 5000, .clk_cfg = LEDC_AUTO_CLK,
    };
    ESP_RETURN_ON_ERROR(ledc_timer_config(&timer), TAG, "backlight timer");
    const ledc_channel_config_t channel = {
        .gpio_num = PIN_BACKLIGHT, .speed_mode = LEDC_LOW_SPEED_MODE, .channel = LEDC_CHANNEL_0,
        .timer_sel = LEDC_TIMER_0, .duty = 0, .flags.output_invert = 1,
    };
    return ledc_channel_config(&channel);
}

esp_err_t display_init(void)
{
    refreshed = xSemaphoreCreateBinary();
    stats.min_us = UINT32_MAX;
    ESP_RETURN_ON_ERROR(backlight_init(), TAG, "backlight");

    esp_ldo_channel_handle_t ldo;
    const esp_ldo_channel_config_t ldo_cfg = { .chan_id = LDO_DSI, .voltage_mv = 2500 };
    ESP_RETURN_ON_ERROR(esp_ldo_acquire_channel(&ldo_cfg, &ldo), TAG, "LDO");
    esp_lcd_dsi_bus_handle_t bus;
    const esp_lcd_dsi_bus_config_t bus_cfg = { .bus_id = 0, .num_data_lanes = 2, .lane_bit_rate_mbps = 500 };
    ESP_RETURN_ON_ERROR(esp_lcd_new_dsi_bus(&bus_cfg, &bus), TAG, "DSI bus");
    esp_lcd_panel_io_handle_t io;
    const esp_lcd_dbi_io_config_t io_cfg = { .virtual_channel = 0, .lcd_cmd_bits = 8, .lcd_param_bits = 8 };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_dbi(bus, &io_cfg, &io), TAG, "DBI");
    const esp_lcd_dpi_panel_config_t cfg = {
        .dpi_clk_src = MIPI_DSI_DPI_CLK_SRC_DEFAULT,
        .dpi_clock_freq_mhz = PIXEL_MHZ,
        .in_color_format = LCD_COLOR_FMT_RGB565,
        .out_color_format = LCD_COLOR_FMT_RGB565,
        .num_fbs = BUFFERS,
        .video_timing = {
            .h_size = LCD_W, .v_size = LCD_H,
            .hsync_pulse_width = H_SYNC, .hsync_back_porch = H_BACK, .hsync_front_porch = H_FRONT,
            .vsync_pulse_width = V_SYNC, .vsync_back_porch = V_BACK, .vsync_front_porch = V_FRONT,
        },
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_dpi(bus, &cfg, &panel), TAG, "DPI");

    const gpio_config_t rst = { .pin_bit_mask = 1ull << PIN_LCD_RST, .mode = GPIO_MODE_OUTPUT };
    ESP_RETURN_ON_ERROR(gpio_config(&rst), TAG, "reset");
    gpio_set_level(PIN_LCD_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level(PIN_LCD_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(20));
    for (const uint8_t *p = panel_setup; p < panel_setup + sizeof panel_setup; p += 2 + p[1])
        ESP_RETURN_ON_ERROR(esp_lcd_panel_io_tx_param(io, p[0], p + 2, p[1]), TAG, "setup");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_io_tx_param(io, 0x11, NULL, 0), TAG, "wake");
    vTaskDelay(pdMS_TO_TICKS(120));
    ESP_RETURN_ON_ERROR(esp_lcd_panel_io_tx_param(io, 0x29, NULL, 0), TAG, "on");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_init(panel), TAG, "start");
    ESP_RETURN_ON_ERROR(esp_lcd_dpi_panel_get_frame_buffer(panel, BUFFERS, (void **)&fb[0], (void **)&fb[1], (void **)&fb[2]),
                        TAG, "frame buffers");
    const esp_lcd_dpi_panel_event_callbacks_t cbs = { .on_vsync = on_vsync };
    ESP_RETURN_ON_ERROR(esp_lcd_dpi_panel_register_event_callbacks(panel, &cbs, NULL), TAG, "callback");

    const ppa_client_config_t srm = { .oper_type = PPA_OPERATION_SRM }, blend = { .oper_type = PPA_OPERATION_BLEND },
                              fill = { .oper_type = PPA_OPERATION_FILL };
    ESP_RETURN_ON_ERROR(ppa_register_client(&srm, &ppa), TAG, "PPA");
    ESP_RETURN_ON_ERROR(ppa_register_client(&blend, &ppa_blend), TAG, "PPA blend");
    return ppa_register_client(&fill, &ppa_fill);
}

uint16_t *display_back(void) { return fb[back]; }

esp_err_t display_picture(const uint16_t *picture, int stride, int w, int h, int x, int y, int out_w, int out_h)
{
    // The view's left edge is the panel's top one: view (x, y) is panel (479 - y, x). USB is at the right, the header below
    const ppa_srm_oper_config_t op = {
        .in = { .buffer = picture, .pic_w = stride, .pic_h = h, .block_w = w, .block_h = h, .srm_cm = PPA_SRM_COLOR_MODE_RGB565 },
        .out = { .buffer = fb[back], .buffer_size = FB_BYTES, .pic_w = LCD_W, .pic_h = LCD_H,
                 .block_offset_x = LCD_W - y - out_h, .block_offset_y = x, .srm_cm = PPA_SRM_COLOR_MODE_RGB565 },
        .rotation_angle = PPA_SRM_ROTATION_ANGLE_270,
        .scale_x = (float)out_w / w, .scale_y = (float)out_h / h,
        .mode = PPA_TRANS_MODE_BLOCKING,
    };
    return ppa_do_scale_rotate_mirror(ppa, &op);
}

esp_err_t display_black(int x, int y, int w, int h)
{
    const ppa_fill_oper_config_t op = {
        .out = { .buffer = fb[back], .buffer_size = FB_BYTES, .pic_w = LCD_W, .pic_h = LCD_H,
                 .block_offset_x = LCD_W - y - h, .block_offset_y = x, .fill_cm = PPA_FILL_COLOR_MODE_RGB565 },
        .fill_block_w = h, .fill_block_h = w,
        .mode = PPA_TRANS_MODE_BLOCKING,
    };
    return ppa_do_fill(ppa_fill, &op);
}

esp_err_t display_overlay(const uint32_t *argb, int x, int y, int w, int h)
{
    const ppa_blend_oper_config_t op = {
        .in_bg = { .buffer = fb[back], .pic_w = LCD_W, .pic_h = LCD_H, .block_w = h, .block_h = w,
                   .block_offset_x = LCD_W - y - h, .block_offset_y = x, .blend_cm = PPA_BLEND_COLOR_MODE_RGB565 },
        .in_fg = { .buffer = argb, .pic_w = h, .pic_h = w, .block_w = h, .block_h = w, .blend_cm = PPA_BLEND_COLOR_MODE_ARGB8888 },
        .out = { .buffer = fb[back], .buffer_size = FB_BYTES, .pic_w = LCD_W, .pic_h = LCD_H,
                 .block_offset_x = LCD_W - y - h, .block_offset_y = x, .blend_cm = PPA_BLEND_COLOR_MODE_RGB565 },
        .mode = PPA_TRANS_MODE_BLOCKING,
    };
    return ppa_do_blend(ppa_blend, &op);
}

void display_set_pal(bool on)
{
    if (on == pal) return;
    pal = on;
    const int front = on ? V_FRONT_PAL : V_FRONT;
    mipi_dsi_host_ll_dpi_set_vertical_timing(MIPI_DSI_LL_GET_HOST(0), V_SYNC, V_BACK, LCD_H, front);
    mipi_dsi_brg_ll_set_vertical_timing(MIPI_DSI_LL_GET_BRG(0), V_SYNC, V_BACK, LCD_H, front);
    mipi_dsi_brg_ll_update_dpi_config(MIPI_DSI_LL_GET_BRG(0));
}

void display_read(uint16_t *view)
{
    const uint16_t *f = fb[(back + BUFFERS - 1) % BUFFERS];
    for (int y = 0; y < VIEW_H; y++)
        for (int x = 0; x < VIEW_W; x++) view[y * VIEW_W + x] = f[x * LCD_W + LCD_W - 1 - y];
}

void display_flip(void)
{
    // One line is enough: it chooses the buffer, and writes that line back from the cache
    esp_lcd_panel_draw_bitmap(panel, 0, 0, LCD_W, 1, fb[back]);
    back = (back + 1) % BUFFERS;
    xSemaphoreTake(refreshed, pdMS_TO_TICKS(100));
}
