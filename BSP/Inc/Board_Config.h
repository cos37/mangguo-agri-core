#ifndef BOARD_CONFIG_H
#define BOARD_CONFIG_H

#include "main.h"

// ---------------------------------------------------------------------------
// HS096T01H13: 0.96" 80x160 ST7735, 16-bit RGB565, 4-wire SPI on SPI1.
// Pins come from CubeMX (main.h) so changing them in the .ioc updates the build:
//   SCK=PA5, MOSI=PA7, CS=PA4, DC=PC4, RST=PC5, BL=PA6
// Note: on the new core board DC (PC4), RST (PC5) and backlight (PA6, low-side
// MOSFET gate to LEDK, high = on) are independent. The old board shared DC and
// backlight on PD3; that caveat no longer applies. PA6 is no longer SPI1 MISO.
// ---------------------------------------------------------------------------
// Display rotation:
//   0 = portrait  80x160  (MADCTL 0xC8, original)
//   1 = landscape 160x80  (90 deg,  MADCTL 0x68)  -- appeared upside down on the board
//   2 = portrait  80x160  (180 deg, MADCTL 0x08)
//   3 = landscape 160x80  (270 deg, MADCTL 0xA8)  <-- current (1 rotated by 180 deg)
// If the landscape image appears upside down, switch between 1 and 3.
#define BOARD_LCD_ROTATION      3

#if (BOARD_LCD_ROTATION == 0) || (BOARD_LCD_ROTATION == 2)
#define BOARD_LCD_WIDTH         80U
#define BOARD_LCD_HEIGHT        160U
// 80x160 ST7735 panels have a 132x162 controller GRAM; these offsets centre it.
#define BOARD_LCD_X_OFFSET      26U
#define BOARD_LCD_Y_OFFSET      1U
#if BOARD_LCD_ROTATION == 0
#define BOARD_LCD_MADCTL        0xC8U   // portrait, MY|MX|RGB
#else
#define BOARD_LCD_MADCTL        0x08U   // portrait 180deg, RGB
#endif
#else
#define BOARD_LCD_WIDTH         160U
#define BOARD_LCD_HEIGHT        80U
// In landscape (MV=1) the GRAM offsets swap: X=1 (row offset), Y=26 (column offset).
#define BOARD_LCD_X_OFFSET      1U
#define BOARD_LCD_Y_OFFSET      23U   // 26 - 3: shift the image up 3 px (user correction)
#if BOARD_LCD_ROTATION == 1
#define BOARD_LCD_MADCTL        0x68U   // landscape 90deg, MX|MV|RGB
#else
#define BOARD_LCD_MADCTL        0xA8U   // landscape 270deg, MY|MV|RGB
#endif
#endif
// 0x20 = INVOFF, 0x21 = INVON. On this panel 0x21 made white show as black
// (verified with lcdtest fill white), so keep inversion off.
#define BOARD_LCD_INVERSION     0x20U

// Fat-fish logo placement: 0=left 80x80 half (default), 1=right 80x80 half,
// 2=both. The rest of the screen is black. The right half of this panel shows
// a hardware "pulled" distortion, so the logo is kept on the healthy left half.
// Use the `logo left|right|both` shell command to redraw without reflashing.
#define BOARD_LOGO_SIDE         0

// SD card detect on PA15 (pulled up): card present pulls the pin low.
#define BOARD_SD_CD_ACTIVE_LOW  1

#define BOARD_LCD_SPI_TIMEOUT_MS 100U

#endif /* BOARD_CONFIG_H */
