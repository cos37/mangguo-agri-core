#ifndef BOARD_CONFIG_H
#define BOARD_CONFIG_H

#include "main.h"

// ---------------------------------------------------------------------------
// HS096T01H13: 0.96" 80x160 ST7735, 16-bit RGB565, 4-wire SPI on SPI1.
// Pins come from CubeMX (main.h) so changing them in the .ioc updates the build:
//   SCK=PA5, MOSI=PA7, CS=PA4, DC=PD3, RST=PD4
// Note: PD3 drives both the panel DC line and an N-MOS gate to LEDA on this
// board. Idle DC is high, which also keeps the backlight on. Commands briefly
// pull PD3 low, so the backlight is gated off for those short command bytes.
// ---------------------------------------------------------------------------
#define BOARD_LCD_WIDTH         80U
#define BOARD_LCD_HEIGHT        160U
// 80x160 ST7735 panels have a 132x162 controller GRAM; these offsets centre it.
#define BOARD_LCD_X_OFFSET      26U
#define BOARD_LCD_Y_OFFSET      1U
#define BOARD_LCD_MADCTL        0xC8U   // portrait, MY|MX|RGB; see reference ST7735S module
#define BOARD_LCD_INVERSION     0x21U   // this panel is normally-black

// SD card detect on PA15 (pulled up): card present pulls the pin low.
#define BOARD_SD_CD_ACTIVE_LOW  1

#define BOARD_LCD_SPI_TIMEOUT_MS 100U

#endif /* BOARD_CONFIG_H */
