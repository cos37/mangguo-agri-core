#ifndef BOARD_MOTOR_H
#define BOARD_MOTOR_H

#include "emm42_motor.h"
#include <stdint.h>

// 四轮 Emm42 共享实例：Shell 台架命令、100Hz 定位任务使用同一组电机对象，
// 避免同一 CAN ID 被重复注册。ID 映射见 Board_Config.h（默认 FL=1,FR=2,RR=3,RL=4）。
#define BOARD_MOTOR_COUNT 4U

typedef enum
{
    BOARD_MOTOR_FL = 0U,
    BOARD_MOTOR_FR = 1U,
    BOARD_MOTOR_RR = 2U,
    BOARD_MOTOR_RL = 3U
} Board_Motor_Pos_t;

void Board_Motor_Init(void);
emm42_motor_t *Board_Motor_Find(uint8_t id);
emm42_motor_t *Board_Motor_GetPosition(Board_Motor_Pos_t pos);
int Board_Motor_Register(uint8_t id);
uint8_t Board_Motor_Count(void);

#endif /* BOARD_MOTOR_H */
