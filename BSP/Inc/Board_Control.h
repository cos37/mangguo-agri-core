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

    // 2026-12-31 诊断：控制任务实际周期与 yaw 的 omega 滤波值，用于排查高速 yaw 极限环。
    uint16_t loop_ms;
    uint16_t loop_max_ms;
    float omega_filt;
    // 摆动指标：车体系横向误差、yaw 误差、角速度的本次运动峰值，用于 PD/LQR A/B。
    float max_lat_err;
    float max_yaw_err;
    float max_omega;
} Board_Control_Status_t;

// 最近的定位判定，按控制任务实际读取顺序保存。停止后保留，下一次命令继续滚动。
#define BOARD_CONTROL_TRACE_DEPTH 40U
typedef enum
{
    BOARD_CONTROL_CHECK_START,
    BOARD_CONTROL_CHECK_PREFLIGHT,
    BOARD_CONTROL_CHECK_RUN
} Board_Control_Check_t;

typedef struct
{
    uint32_t tick_ms;
    uint32_t age_ms;
    uint32_t updates;
    uint32_t missed;
    uint32_t lost_ms;
    uint8_t stage;            // Board_Control_Check_t
    uint8_t read_ok;
    uint8_t enabled;
    uint8_t valid;
    uint8_t wheel_ok;
    uint8_t pos_fresh_mask;
    uint8_t pos_query_fail_mask;
    uint8_t rejected;         // 此次检查直接拒绝启动或触发 EKF 停车
} Board_Control_Trace_t;

// 返回最近 capacity 条，按时间从旧到新。只复制，不在控制循环内打印。
uint32_t Board_Control_GetTrace(Board_Control_Trace_t *out, uint32_t capacity);

void Board_Control_Init(void);

// 相对当前车体移动 dx（前）、dy（左），单位 m；yaw 保持当前值。
// 到达目标附近并稳定约 300ms 后自动停车；超时也停车。
int Board_Control_StartMove(float dx_m, float dy_m, uint32_t timeout_ms);

// 连续路径：位置模式运行中只更新世界系目标，不停止/不重新使能/不重新预检。
// 用于形状测试在段间快速换向；保留当前 yaw_ref 与速度连续性。
// 返回 BOARD_CONTROL_OK；若当前未处于位置模式运行则返回 BOARD_CONTROL_ERR_NOT_READY。
int Board_Control_UpdateTarget(float x_ref, float y_ref, uint32_t timeout_ms);

// 连续速度曲线：速度模式运行中只更新车体系 vx/vy 前馈，不停止/不重新预检。
// 总超时沿用 StartVelocity 的设置；返回 OK 或 ERR_NOT_READY/ERR_ARG。
int Board_Control_UpdateVelocity(float vx_mps, float vy_mps);

// 车体系速度模式：vx、vy 单位 m/s；yaw 保持当前值；超时停车。
int Board_Control_StartVelocity(float vx_mps, float vy_mps, uint32_t timeout_ms);

// 位置保持：目标为当前位姿；timeout_ms=0 表示一直保持，直到 control stop。
int Board_Control_Hold(uint32_t timeout_ms);

void Board_Control_Stop(void);
// 自动测试失败时也停轮、失能，但保留触发停车的原因。
void Board_Control_StopWithReason(Board_Control_Reason_t reason);
uint8_t Board_Control_IsActive(void);
uint8_t Board_Control_GetStatus(Board_Control_Status_t *out);

// 控制器选择：0=LQR（原 100Hz/50Hz 整定路径），1=简单 PD+前馈（默认，先验证 EKF）。
void Board_Control_SetController(uint8_t use_pd);
uint8_t Board_Control_GetController(void);

// 2027-01-01：yaw 环独立调参。PD+FF 下 yaw 用 PD(+可选 I)，其余位置/速度环不变。
typedef struct
{
    float kp;        // yaw 误差 -> omega (rad/s per rad)
    float kd;        // omega 阻尼
    float ki;        // yaw 积分（默认 0）
    float slew;      // omega_cmd 每拍最大变化 (rad/s per 10ms 以上一拍，按实际周期折算见实现)
    float lpf;       // HWT101 omega 一阶 LPF 系数
    float db_deg;    // yaw 死区（度）
    float db_omega;  // omega 死区（rad/s）
} Board_Control_YawPid_t;

// 只做原地 yaw：位置参考锁定当前值，yaw_ref 为绝对目标（rad）。
// 2027-01-01 调参语义：持续闭环，到目标不自动停（auto_stop=0）；timeout_ms=0 表示无限，
// 直到 yaw stop / control stop；yaw-only 跳过 25°/500ms 大误差保护和 500ms 缺轮 EKF 保护。
int Board_Control_StartYaw(float yaw_ref, uint32_t timeout_ms);
// 原地转到 yaw_ref 并自动 TARGET 停车（供底盘上层接口使用；StartYaw 仍是持续闭环调参语义）。
// 大角度起步不触发 25°/500ms yaw 保护；timeout_ms 必须 >=100ms。
int Board_Control_StartYawTarget(float yaw_ref, uint32_t timeout_ms);
int Board_Control_SetYawPid(float kp, float kd, float ki);
int Board_Control_SetYawDynamics(float slew, float lpf);
int Board_Control_SetYawDeadband(float deg, float omega);
void Board_Control_GetYawPid(Board_Control_YawPid_t *out);
void Board_Control_ResetYawPid(void);

#endif /* BOARD_CONTROL_H */
