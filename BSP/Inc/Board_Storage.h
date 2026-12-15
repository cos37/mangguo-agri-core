#ifndef BOARD_STORAGE_H
#define BOARD_STORAGE_H

#include "ff.h"

FRESULT Board_Storage_Mount(void);
void Board_Storage_Unmount(void);
uint8_t Board_Storage_IsMounted(void);
FRESULT Board_Storage_GetUsage(uint32_t *free_mb, uint32_t *total_mb);

#endif /* BOARD_STORAGE_H */
