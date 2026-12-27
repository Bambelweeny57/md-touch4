// Waveshare ESP32-P4-WIFI6-Touch-LCD-4.3
#pragma once

// LCD: ST7701, MIPI DSI, 2 lanes. As the panel is: portrait
#define LCD_W           480
#define LCD_H           800
#define PIN_LCD_RST     27
#define PIN_BACKLIGHT   26          // low = on
#define LDO_DSI         3           // 2.5 V for the MIPI PHY
#define LDO_SD          4           // the card's I/O

// I2C: touch (GT911) and sound (ES8311 at 0x18, ES7210)
#define PIN_I2C_SDA     7
#define PIN_I2C_SCL     8
#define PIN_TOUCH_RST   23

#define PIN_I2S_MCLK    13
#define PIN_I2S_BCLK    12
#define PIN_I2S_WS      10
#define PIN_I2S_DOUT    9
#define PIN_AMPLIFIER   53          // high = on

// microSD, SDMMC slot 0
#define PIN_SD_CLK      43
#define PIN_SD_CMD      44
#define PIN_SD_D0       39
#define PIN_SD_D1       40
#define PIN_SD_D2       41
#define PIN_SD_D3       42
