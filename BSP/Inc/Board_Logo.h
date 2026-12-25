#ifndef BOARD_LOGO_H
#define BOARD_LOGO_H

#include <stdint.h>

// Fat-fish logo on the 160x80 display. `side`: 0=left 80x80 half (default,
// healthy half), 1=right 80x80 half, 2=both. Clears the panel to black, draws
// the 80x80 RGB565 logo and turns the backlight on. Blocking; call from a task.
void Board_Logo_Show(uint8_t side);

// Draws the logo according to BOARD_LOGO_SIDE (Board_Config.h).
void Board_Logo_ShowDefault(void);

#endif /* BOARD_LOGO_H */
