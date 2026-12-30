#ifndef BOARD_CAN_H
#define BOARD_CAN_H

#include <stdint.h>

// 双 CAN 1Mbps（Emm42）：每条总线独立 FIFO0 pass-all 过滤器，打开 RX/TX 中断。
// CAN2 必须在 CAN1 启动之后启动（CAN2 过滤器由 CAN1 主控）。
int Board_Can1_Start(void);
int Board_Can2_Start(void);
uint8_t Board_Can1_IsStarted(void);
uint8_t Board_Can2_IsStarted(void);
uint8_t Board_Can_IsStarted(uint8_t bus); // bus=1/2
int Board_Can_StartResult(uint8_t bus);   // 0=OK, -1 未尝试, -2 过滤器, -3 Start, -4 通知

#endif /* BOARD_CAN_H */
