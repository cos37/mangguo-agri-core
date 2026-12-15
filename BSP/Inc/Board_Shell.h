#ifndef BOARD_SHELL_H
#define BOARD_SHELL_H

#include "shell.h"

// Bind LetterShell to USART1. Call once in the shell task after scheduler start.
void Board_Shell_Init(void);
Shell *Board_Shell_Get(void);

#endif /* BOARD_SHELL_H */
