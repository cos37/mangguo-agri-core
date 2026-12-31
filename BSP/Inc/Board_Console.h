#ifndef BOARD_CONSOLE_H
#define BOARD_CONSOLE_H

#include <stdint.h>

// USART1 (PA9/PA10, 115200 8N1) console used by LetterShell.
// RX: one-byte interrupt -> FreeRTOS stream buffer (256B).
// TX: DMA2 Stream7 from a 4KB ring buffer; writes are non-blocking, the
// transmit-complete ISR starts the next chunk. A blocking write used to wait
// up to 2s per 256B chunk; that was removed so a stalled UART/USB can never
// stall the shell task.
typedef struct
{
    uint32_t tx_bytes;
    uint32_t tx_drop;
    uint32_t tx_err;
    uint32_t rx_bytes;
    uint32_t rx_drop;
    uint32_t rx_ore;
    uint32_t rx_err;
    uint32_t rx_rearm_fail;
} Board_Console_Stats_t;

void Board_Console_Init(void);
short Board_Console_Write(char *data, unsigned short len);
short Board_Console_Read(char *data, unsigned short len);
void Board_Console_GetStats(Board_Console_Stats_t *out);

#endif /* BOARD_CONSOLE_H */
