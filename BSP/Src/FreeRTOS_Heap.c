#include "FreeRTOS.h"
#include <stdint.h>

// The kernel is in OpenLib/FreeRTOS, but the memory placement is application
// policy: keep the FreeRTOS heap in the 64KB CCMRAM, away from main SRAM used
// by DMA buffers. DMA cannot access CCMRAM, so never pass this heap directly
// to a DMA transfer.
#if (configAPPLICATION_ALLOCATED_HEAP == 1)
uint8_t ucHeap[configTOTAL_HEAP_SIZE] __attribute__((section(".ccmram"), aligned(8)));
#endif
