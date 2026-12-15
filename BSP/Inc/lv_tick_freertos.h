#ifndef LV_TICK_FREERTOS_H
#define LV_TICK_FREERTOS_H

#include "FreeRTOS.h"
#include "task.h"

// LVGL 8.3 tick requires milliseconds. With configTICK_RATE_HZ = 1000 this is
// one-to-one with the RTOS tick.
#define BOARD_LVGL_TICK_MS() ((uint32_t)xTaskGetTickCount() * (uint32_t)portTICK_PERIOD_MS)

#endif /* LV_TICK_FREERTOS_H */
