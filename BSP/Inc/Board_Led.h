#ifndef BOARD_LED_H
#define BOARD_LED_H

#include <stdint.h>

// 核心板 LED2（PC13，高=亮）与按键 KEY1~3（PC0~2，低有效）。
// 启动默认点亮 LED；KEY1 切换、KEY2 强制亮、KEY3 强制灭；shell `led` 也可控制。
void Board_Led_Init(void);
void Board_Led_Set(uint8_t on);
void Board_Led_Toggle(void);
uint8_t Board_Led_IsOn(void);

#endif /* BOARD_LED_H */
