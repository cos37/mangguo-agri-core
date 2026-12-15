#ifndef BOARD_LVGL_H
#define BOARD_LVGL_H

#include <stdint.h>

// Initializes the ST7735 panel, LVGL, the display driver and the demo UI.
// Call from one task only after the FreeRTOS scheduler has started.
void Board_Lvgl_Init(void);

// Runs lv_timer_handler() and returns the delay suggested by LVGL (ms).
uint32_t Board_Lvgl_Process(void);

#endif /* BOARD_LVGL_H */
