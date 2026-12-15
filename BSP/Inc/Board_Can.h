#ifndef BOARD_CAN_H
#define BOARD_CAN_H

#include <stdint.h>

// CAN1 1Mbps（Emm42 沿用旧工程设置）：FIFO0 pass-all 过滤器，打开 RX 中断。
int Board_Can1_Start(void);
uint8_t Board_Can1_IsStarted(void);

#endif /* BOARD_CAN_H */
