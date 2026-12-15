#ifndef BOARD_SD_H
#define BOARD_SD_H

#include <stdint.h>

typedef struct
{
    uint8_t present;
    uint8_t initialized;
    uint8_t card_type;     // 0: SDSC/SDHC, see HAL_SD_CardTypeDef
    uint32_t block_count;  // logical 512-byte blocks
    uint32_t block_size;
} Board_Sd_Info_t;

// Configure the CD input pin before SDIO init.
void Board_Sd_EarlyInit(void);

// 1 when a card is detected on PA15 (active low for this board).
uint8_t Board_Sd_CdPresent(void);

// Check CD and initialize the SDIO peripheral/card. Returns 1 on success.
uint8_t Board_Sd_TryInit(void);

uint8_t Board_Sd_IsReady(void);
void Board_Sd_GetInfo(Board_Sd_Info_t *info);

#endif /* BOARD_SD_H */
