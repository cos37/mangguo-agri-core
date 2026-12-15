#ifndef BOARD_INIT_H
#define BOARD_INIT_H

// Configure board-specific pins before CubeMX peripheral init. Called from
// USER CODE BEGIN SysInit so SD_CD is ready before MX_SDIO_SD_Init runs.
void Board_EarlyInit(void);

#endif /* BOARD_INIT_H */
