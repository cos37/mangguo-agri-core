#ifndef BOARD_CHASSIS_H
#define BOARD_CHASSIS_H

#include <stdint.h>

/**
 * @file Board_Chassis.h
 * @brief 底盘对外接口（上层只包含本文件，不直接依赖控制环/EKF/电机驱动实现）。
 *
 * 坐标系：原点为 EKF 复位时的位置；x 向前、y 向左、yaw 逆时针为正，单位 m/rad。
 * 速度：vx/vy 为车体系（前/左），omega 为 yaw 角速度，单位 m/s、rad/s。
 *
 * 使用约定：
 * - 启动顺序：App 完成 CAN/电机/传感器初始化后调用 Board_Chassis_Init()；
 *   上层调用 Board_Chassis_EnableLocalization()，等 Board_Chassis_IsReady()==1 再发运动。
 * - 运动命令均非阻塞，成功后通过 Board_Chassis_GetStatus() 查询状态/结果。
 * - 位置/原地转向命令由控制环自动判到位停车；速度/保持命令需超时或显式 Stop。
 * - 新的运动命令会先停止正在执行的命令，再预检并启动；预检失败时保持停车。
 * - 运动命令应由一个上层任务串行发起；状态/位姿读取可从其他任务调用。
 * - 不要在上层并发调用 Board_Control_* / Board_Localization_* / Board_Motor_* 等内部接口；
 *   调试 Shell 的 control/yaw/shape 命令与上层运动互斥使用。
 * - 运行期不做动态内存分配；初始化阶段由下层创建固定任务和互斥量。
 *   命令内部只等预检完成，不阻塞等待运动到位。
 */

typedef enum
{
    BOARD_CHASSIS_OK = 0,
    BOARD_CHASSIS_ERR_ARG = -1,           // 参数非法
    BOARD_CHASSIS_ERR_LOCALIZATION = -2,  // EKF 未启用/无效/缺轮，或读取位姿失败
    BOARD_CHASSIS_ERR_BUS = -3,           // CAN/Emm42 预检失败
    BOARD_CHASSIS_ERR_NOT_READY = -4,     // 底盘未初始化或下层尚未就绪
    BOARD_CHASSIS_ERR_FAULT = -5          // 其他内部错误
} Board_Chassis_Result_t;

typedef enum
{
    BOARD_CHASSIS_STATE_IDLE = 0,         // 无动作、无历史结果
    BOARD_CHASSIS_STATE_RUNNING,          // 正在执行
    BOARD_CHASSIS_STATE_DONE,             // 位置/转向目标到达并停车
    BOARD_CHASSIS_STATE_STOPPED,          // 被 Stop 主动停止
    BOARD_CHASSIS_STATE_FAILED            // 超时/EKF/CAN/YAW 等异常停车
} Board_Chassis_State_t;

typedef enum
{
    BOARD_CHASSIS_MODE_IDLE = 0,
    BOARD_CHASSIS_MODE_POSITION,          // 位置/保持/原地转向（内部按需组合）
    BOARD_CHASSIS_MODE_VELOCITY           // 车体系速度
} Board_Chassis_Mode_t;

typedef enum
{
    BOARD_CHASSIS_REASON_NONE = 0,
    BOARD_CHASSIS_REASON_TARGET,          // 到位/完成
    BOARD_CHASSIS_REASON_STOPPED,         // 上层 Stop
    BOARD_CHASSIS_REASON_TIMEOUT,         // 命令超时
    BOARD_CHASSIS_REASON_LOCALIZATION,    // EKF 保护/缺轮/无效
    BOARD_CHASSIS_REASON_BUS,             // CAN/电机预检失败
    BOARD_CHASSIS_REASON_CONTROL,         // 控制环内部故障
    BOARD_CHASSIS_REASON_YAW              // yaw 保护触发
} Board_Chassis_Reason_t;

typedef struct
{
    float x;          // m，向前
    float y;          // m，向左
    float yaw;        // rad，逆时针为正
    float vx;         // m/s，车体系向前
    float vy;         // m/s，车体系向左
    float omega;      // rad/s，yaw 角速度
    uint8_t valid;    // 位姿是否有效
    uint8_t enabled;  // EKF 是否启用
    uint8_t ready;    // EKF 启用且当前反馈可用于起步预检
} Board_Chassis_Pose_t;

typedef struct
{
    Board_Chassis_State_t state;
    Board_Chassis_Mode_t mode;
    Board_Chassis_Reason_t reason;
    uint8_t active;                // 1=控制任务正在执行命令
    uint8_t localization_enabled;
    uint8_t localization_valid;
    uint8_t ready;
    uint32_t timeout_ms;
    uint32_t elapsed_ms;

    float x_ref;                   // 当前世界系目标（位置模式）
    float y_ref;
    float yaw_ref;
    float x;                       // 当前世界系位姿
    float y;
    float yaw;
    float vx;                      // 当前车体系速度
    float vy;
    float omega;
    float ex;                      // 当前误差（x/y 世界系，eyaw rad）
    float ey;
    float eyaw;
    float vx_cmd;                  // 控制环当前输出（车体系/rad/s）
    float vy_cmd;
    float omega_cmd;
} Board_Chassis_Status_t;

// 初始化定位 EKF 任务和控制任务。上层调用一次；App_Init 已统一调用本接口。
void Board_Chassis_Init(void);

// 启用/停用定位。Enable 时若从停用变启用，EKF 会以当前位姿重新建立原点；
// Disable 会先 Stop 控制再关 EKF，避免运动中失去定位。
int Board_Chassis_EnableLocalization(void);
int Board_Chassis_DisableLocalization(void);

// 停止控制并把 EKF 原点重置到当前位置；调用时会先 Stop。
int Board_Chassis_ResetPose(void);

// 当前是否可直接起步：EKF 已启用、位姿有效且四轮位置反馈齐全。
uint8_t Board_Chassis_IsReady(void);

// 读取位姿；返回 1=成功得到快照（即使 valid=0），0=参数/快照读取失败。
uint8_t Board_Chassis_GetPose(Board_Chassis_Pose_t *out);

// 读取控制状态并附带当前位姿；返回 1=成功，0=参数/下层未就绪。
uint8_t Board_Chassis_GetStatus(Board_Chassis_Status_t *out);

// 是否正在执行命令。
uint8_t Board_Chassis_IsBusy(void);

// 相对当前车体移动 (dx=前, dy=左)，m；保持当前 yaw；到位并稳定后自动停车。
int Board_Chassis_Move(float dx_m, float dy_m, uint32_t timeout_ms);

// 移动到世界系绝对点 (x_m, y_m)，保持当前 yaw；到位并稳定后自动停车。
int Board_Chassis_MoveTo(float x_m, float y_m, uint32_t timeout_ms);

// 原地转到绝对 yaw（rad），到位后自动 TARGET 停车。
int Board_Chassis_TurnTo(float yaw_rad, uint32_t timeout_ms);

// 相对当前 yaw 转 delta_yaw（rad），到位后自动 TARGET 停车。
int Board_Chassis_TurnBy(float delta_yaw_rad, uint32_t timeout_ms);

// 位置保持；timeout_ms=0 表示一直保持，直到 Stop；超时则自动停车。
int Board_Chassis_Hold(uint32_t timeout_ms);

// 车体系速度模式；vx/vy 为前/左，m/s；超时自动停车；不会自动 TARGET。
int Board_Chassis_SetVelocity(float vx_mps, float vy_mps, uint32_t timeout_ms);

// 位置模式运行中只更新世界系目标，不停止/不重新预检；需当前处于位置模式。
int Board_Chassis_UpdateTarget(float x_m, float y_m, uint32_t timeout_ms);

// 速度模式运行中只更新车体系速度前馈，不停止/不重新预检；需当前处于速度模式。
int Board_Chassis_UpdateVelocity(float vx_mps, float vy_mps);

// 立即停止并失能四轮；保留最近一次停止原因。
int Board_Chassis_Stop(void);

#endif /* BOARD_CHASSIS_H */
