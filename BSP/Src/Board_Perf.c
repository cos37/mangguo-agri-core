// DWT cycle counter for FreeRTOS run-time statistics / CPU load measurements.
// 168 MHz CYCCNT wraps every 25.5 s; measurements use short windows (< 10 s).
#include "Board_Perf.h"
#include "main.h"

static uint8_t s_perf_init;

void Board_Perf_Init(void)
{
    if (s_perf_init)
    {
        return;
    }
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0U;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
    s_perf_init = 1U;
}

uint32_t Board_Perf_GetCycles(void)
{
    return DWT->CYCCNT;
}
