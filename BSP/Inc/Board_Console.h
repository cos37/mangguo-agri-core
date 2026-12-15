#ifndef BOARD_CONSOLE_H
#define BOARD_CONSOLE_H

// USART1 (PA9/PA10, 115200 8N1) console used by LetterShell.
// RX: one-byte interrupt -> FreeRTOS stream buffer.
// TX: DMA2 Stream7, caller blocks until the transfer completes.
void Board_Console_Init(void);
short Board_Console_Write(char *data, unsigned short len);
short Board_Console_Read(char *data, unsigned short len);

#endif /* BOARD_CONSOLE_H */
