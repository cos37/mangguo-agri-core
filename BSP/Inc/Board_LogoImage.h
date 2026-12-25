#ifndef BOARD_LOGO_IMAGE_H
#define BOARD_LOGO_IMAGE_H

#include <stdint.h>

#define BOARD_LOGO_IMAGE_WIDTH   80U
#define BOARD_LOGO_IMAGE_HEIGHT  80U
#define BOARD_LOGO_IMAGE_BYTES   (BOARD_LOGO_IMAGE_WIDTH * BOARD_LOGO_IMAGE_HEIGHT * 2U)

// RGB565 big-endian bytes, row-major, 80x80 (肥鱼图2.png, drawn on the left/healthy half by default).
extern const uint8_t board_logo_rgb565[BOARD_LOGO_IMAGE_BYTES];

#endif /* BOARD_LOGO_IMAGE_H */
