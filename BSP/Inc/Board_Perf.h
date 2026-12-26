#ifndef BOARD_PERF_H
#define BOARD_PERF_H

#include <stdint.h>

// DWT cycle counter used as the FreeRTOS run-time stats time base (168 MHz).
void Board_Perf_Init(void);
uint32_t Board_Perf_GetCycles(void);

#endif /* BOARD_PERF_H */
