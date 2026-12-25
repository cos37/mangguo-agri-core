#ifndef BOARD_LCD_H
#define BOARD_LCD_H

#include <stdint.h>

typedef void (*Board_Lcd_TxDoneHook_t)(void);

// Early pin setup (safe before CubeMX MX_GPIO_Init/MX_SPI1_Init).
void Board_Lcd_EarlyInit(void);

// Reset and initialize the ST7735 panel. Call after MX_SPI1_Init().
void Board_Lcd_Init(void);

// Switch the LCD backlight (PA6 low-side MOSFET gate, high = on).
void Board_Lcd_SetBacklight(uint8_t on);

// Bus ownership helpers for DMA pixel streams. Acquire waits for the previous
// DMA transfer to finish; Release returns the bus when no DMA was started.
void Board_Lcd_BusAcquire(void);
void Board_Lcd_BusRelease(void);

// Set the GRAM window for a flush, then select the RAM-write command.
uint8_t Board_Lcd_SetWindow(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2);

// Start an asynchronous SPI DMA pixel transfer. On success returns 1 and the
// hook is invoked from the DMA completion ISR; on failure returns 0 and the
// caller still owns the bus (call Board_Lcd_BusRelease()).
uint8_t Board_Lcd_StartPixelsDma(const uint8_t *data, uint32_t len);

// Hook is called from ISR context after CS is deasserted.
void Board_Lcd_SetTxDoneHook(Board_Lcd_TxDoneHook_t hook);

// Blocking RGB565 image write. `data` is big-endian pixel bytes, row-major,
// w*h*2 bytes; the caller must keep the rectangle inside the panel.
uint8_t Board_Lcd_DrawImage(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                            const uint8_t *data);

// Blocking solid-colour rectangle (RGB565, panel byte order handled here).
uint8_t Board_Lcd_FillRect(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                           uint16_t rgb565);

// Diagnostic helpers used by the `lcdtest` / `logo` shell commands. They use
// blocking SPI transfers and take the LCD bus semaphore.
uint8_t Board_Lcd_FillScreen(uint16_t rgb565);
uint8_t Board_Lcd_DrawColorBars(void);
uint8_t Board_Lcd_DrawCheckerboard(void);
uint8_t Board_Lcd_SetSpiPrescaler(uint8_t div);   // 2, 4, 8 or 16

#endif /* BOARD_LCD_H */
