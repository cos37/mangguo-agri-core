#ifndef BOARD_MOTOR_H
#define BOARD_MOTOR_H

#include "emm42_motor.h"
#include <stdint.h>

// 四轮 Emm42 共享实例：Shell 台架命令、100Hz 定位任务使用同一组电机对象，
// 避免同一 CAN ID 被重复注册。ID 映射见 Board_Config.h（3/4 号对调后 FL=1,FR=2,RR=4,RL=3）。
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
// 轮位/ID 对应的 CAN 总线号（1=CAN1, 2=CAN2, 0=未映射）；映射见 Board_Config.h。
uint8_t Board_Motor_CanForId(uint8_t id);
// 向每条已注册电机所在总线各发一次广播 FF 66 同步触发（双 CAN 用）。
int Board_Motor_BroadcastSyncTrigger(void);

// 四轮同步/使能接口：轮速顺序 FL, FR, RL, RR（与 EKF 一致），单位是轮子 rpm，
// 正数 = 车前进时该轮方向；内部按 BOARD_WHEEL_SIGN_* 换算成电机原始方向。
// SetWheelRpmSync 先给四轮下发 sync=1 的速度，再广播 FF 66 同步触发。
int Board_Motor_EnableAll(uint8_t enable, uint8_t wait_ack);
int Board_Motor_StopAll(void);
int Board_Motor_SetWheelRpmSync(const float wheel_rpm[4], uint8_t acc, uint8_t wait_ack);
// 100Hz 试验：四轮直接 sync=0 速度（无 FF66 触发），省去每拍 2 个触发帧；
// 四轮命令在 TX 队列中按序连续发出，间隔 <0.5ms；ACK 仍异步回传。
int Board_Motor_SetWheelRpmStream(const float wheel_rpm[4], uint8_t acc);

#endif /* BOARD_MOTOR_H */
