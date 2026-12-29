#ifndef BOARD_CONTROL_H
#define BOARD_CONTROL_H

#include <stdint.h>

// 直行/横行 LQR 控制层：EKF 位姿 -> mecanum_lqr -> 麦轮逆运动学 ->
// Board_Motor_SetWheelRpmSync（四轮 sync=1 + FF 66 同步触发）。
// 场景：基本不拐弯，直行/横行/停车保持，yaw 保持当前值。
// 注意：启动前做一次四轮 enable + 零速同步 ACK 预检，防止 CAN 丢帧时只驱动部分轮。

typedef enum
{
    BOARD_CONTROL_MODE_IDLE = 0,
    BOARD_CONTROL_MODE_VELOCITY,
    BOARD_CONTROL_MODE_POSITION
} Board_Control_Mode_t;

typedef enum
{
    BOARD_CONTROL_REASON_NONE = 0,
    BOARD_CONTROL_REASON_USER,
    BOARD_CONTROL_REASON_TARGET,
    BOARD_CONTROL_REASON_TIMEOUT,
    BOARD_CONTROL_REASON_EKF,
    BOARD_CONTROL_REASON_BUS,
    BOARD_CONTROL_REASON_LQR,
    BOARD_CONTROL_REASON_YAW
} Board_Control_Reason_t;

typedef enum
{
    BOARD_CONTROL_OK = 0,
    BOARD_CONTROL_ERR_ARG = -1,
    BOARD_CONTROL_ERR_EKF = -2,
    BOARD_CONTROL_ERR_BUS = -3,
    BOARD_CONTROL_ERR_NOT_READY = -4
} Board_Control_Result_t;

typedef struct
{
    uint8_t active;
    uint8_t mode;               // Board_Control_Mode_t
    uint8_t reason;             // Board_Control_Reason_t
    uint8_t controller;         // 0=LQR, 1=PD+前馈（yaw PD + 位置P/速度阻尼）
    uint32_t timeout_ms;
    uint32_t elapsed_ms;

    float x_ref;
    float y_ref;
    float yaw_ref;

    float x;
    float y;
    float yaw;
    float vx;
    float vy;
    float omega;

    float ex;
    float ey;
    float eyaw;

    float vx_cmd;
    float vy_cmd;
    float omega_cmd;
} Board_Control_Status_t;

void Board_Control_Init(void);

// 相对当前车体移动 dx（前）、dy（左），单位 m；yaw 保持当前值。
// 到达目标附近并稳定约 300ms 后自动停车；超时也停车。
int Board_Control_StartMove(float dx_m, float dy_m, uint32_t timeout_ms);

// 车体系速度模式：vx、vy 单位 m/s；yaw 保持当前值；超时停车。
int Board_Control_StartVelocity(float vx_mps, float vy_mps, uint32_t timeout_ms);

// 位置保持：目标为当前位姿；timeout_ms=0 表示一直保持，直到 control stop。
int Board_Control_Hold(uint32_t timeout_ms);

void Board_Control_Stop(void);
uint8_t Board_Control_IsActive(void);
uint8_t Board_Control_GetStatus(Board_Control_Status_t *out);

// 控制器选择：0=LQR（原 100Hz/50Hz 整定路径），1=简单 PD+前馈（默认，先验证 EKF）。
void Board_Control_SetController(uint8_t use_pd);
uint8_t Board_Control_GetController(void);

#endif /* BOARD_CONTROL_H */
