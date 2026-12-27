/**
 * @file    mecanum_lqr.h
 * @brief   X 型麦克纳姆轮 LQR 速度/位置控制器（内环 LQR + 外环位置 P，纯 C99，无 HAL/RTOS）。
 *
 * 适用场景（2026-12-27 与用户确认的比赛动作）：
 *   - 基本不拐弯：直行、横移（跨垄）、停车保持，yaw 保持恒定；
 *   - 不做复杂曲线/原地转向路径；保留 yaw 闭环仅用于初始航向偏差与扰动恢复。
 *
 * 坐标系与单位（与 Model/KF 的 EKF 完全一致）：
 *   - 车体：x 向前、y 向左、yaw 逆时针为正（右手系，z 向上）；
 *   - 世界系：x/y 为 EKF 输出的位置，yaw 为 EKF 输出的航向；
 *   - 单位：m、m/s、rad、rad/s；控制周期默认 100 Hz（dt = 0.01 s）。
 *
 * 控制结构：
 *   1) 内环 LQR：状态 x = [vx, vy, yaw, omega]^T，输入 u = [vx_cmd, vy_cmd, omega_cmd]^T；
 *      执行器一阶模型（ZOH 离散，dt = 0.01 s，tau_v = tau_w = 0.10 s）：
 *          vx_dot    = (vx_cmd - vx) / tau_v
 *          vy_dot    = (vy_cmd - vy) / tau_v
 *          yaw_dot   = omega
 *          omega_dot = (omega_cmd - omega) / tau_w
 *      平衡点 x_ref = [vx_ref, vy_ref, yaw_ref, 0]^T，控制律：
 *          u = [vx_ref, vy_ref, 0]^T - K * (x - x_ref)
 *      yaw 误差做 ±π 包裹；输出在 [-max_vx, max_vx] x [-max_vy, max_vy] x
 *      [-max_omega, max_omega] 内限幅。
 *   2) 外环位置 P（仅位置模式）：世界系误差旋到车体系
 *          e_b = R(-yaw) * (p_ref - p)
 *          vx_ref = clamp(vx_ff + kp_x * e_bx, ±max_vx)
 *          vy_ref = clamp(vy_ff + kp_y * e_by, ±max_vy)
 *      纯速度模式直接使用 vx_ff/vy_ff，位置不参与。
 *
 * 默认参数（mecanum_lqr_init() 内置，由主机仿真整定）：
 *   dt = 0.01 s，tau_v = tau_w = 0.10 s，kp_x = kp_y = 2.5 1/s；
 *   max_vx = 0.4 m/s，max_vy = 0.4 m/s，max_omega = 1.5 rad/s；
 *   Q = diag(25, 25, 200, 10)，R = diag(1, 1, 1)；
 *   K = [[ 3.1648428,  0,          0,          0        ],
 *        [ 0,          3.1648428,  0,          0        ],
 *        [ 0,          0,          12.353309,  2.3140104]]。
 *   默认 K 为上述 Q/R 的离散 DARE 解；mecanum_lqr_compute_gain() 可按当前字段重算
 *   （内部用 double 迭代，仅用于调参/辨识后重算，不要在 100 Hz 控制环里调用）。
 *
 * 使用示例（每 10 ms 调用一次）：
 * @code
 * mecanum_lqr_t ctrl;
 * mecanum_pose_t pose;
 * float vx_cmd, vy_cmd, omega_cmd;
 *
 * mecanum_lqr_init(&ctrl);
 * // pose/vx/vy/omega 来自 EKF + 轮速；
 * mecanum_lqr_step(&ctrl, MECANUM_LQR_MODE_POSITION,
 *                  0.60f, 0.00f, 0.00f, 0.0f, 0.0f,
 *                  &pose, vx, vy, omega,
 *                  &vx_cmd, &vy_cmd, &omega_cmd);
 * // vx_cmd/vy_cmd/omega_cmd 为车体系速度指令，交麦轮逆运动学 + 同步下发。
 * @endcode
 *
 * 注意：
 *   - 本库不包含麦轮逆运动学、CAN/Emm42 下发、EKF 或 RTOS 调用，全部由调用方完成；
 *   - 输入 `pose` 为 EKF 世界系位姿；`vx/vy/omega` 为车体系速度（EKF 估计或轮速融合值）；
 *   - 位置模式无积分器：理想一阶执行器 + 无持续扰动时无静差；打滑/地毯/坡度造成的
 *     持续偏差需靠 EKF 精度、增益调度或上层补偿解决（见 README 限制）；
 *   - 本模块只做直行/横移/停车保持；不实现转弯路径跟踪或原地转轨迹规划。
 */
#ifndef MECANUM_LQR_H
#define MECANUM_LQR_H

#include "mecanum_ekf.h" /* mecanum_pose_t */
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MECANUM_LQR_STATE_DIM 4U /**< 内环状态维数 [vx, vy, yaw, omega] */
#define MECANUM_LQR_INPUT_DIM 3U /**< 内环输入维数 [vx_cmd, vy_cmd, omega_cmd] */

/** @brief 控制器工作模式。 */
typedef enum
{
    MECANUM_LQR_MODE_VELOCITY = 0, /**< 纯速度模式：忽略 x_ref/y_ref，参考速度为 vx_ff/vy_ff */
    MECANUM_LQR_MODE_POSITION = 1  /**< 位置模式：x_ref/y_ref 为世界系目标，外环 P + 前馈 */
} mecanum_lqr_mode_t;

/**
 * @brief LQR 控制器实例（固定容量、无动态内存）。
 *
 * 前 9 个字段为对外契约字段，可在 init 后读取或按文档修改；其余为权重与诊断字段。
 * 结构体赋值可安全复制（测试/对比模式使用）；step 只写 last_raw/last_sat_mask 诊断字段。
 */
typedef struct
{
    float dt;         /**< 控制周期 s，默认 0.01（100 Hz） */
    float tau_v;      /**< 车体 x/y 速度执行器一阶时间常数 s，默认 0.10 */
    float tau_w;      /**< 车体角速度执行器一阶时间常数 s，默认 0.10 */
    float kp_x;       /**< 外环 x 位置比例增益 1/s，默认 2.5 */
    float kp_y;       /**< 外环 y 位置比例增益 1/s，默认 2.5 */
    float max_vx;     /**< 车体 vx 指令限幅 m/s（正数），默认 0.4 */
    float max_vy;     /**< 车体 vy 指令限幅 m/s（正数），默认 0.4 */
    float max_omega;  /**< 车体 omega 指令限幅 rad/s（正数），默认 1.5 */
    float k[3][4];    /**< LQR 反馈增益，u = u_ref - K*(x - x_ref)；默认值见文件头 */

    /* 以下为整定权重（DARE 用）与诊断字段，可读；修改后调用 compute_gain() 重算 K。 */
    float q_vx;    /**< 状态 vx 误差权重，默认 25 */
    float q_vy;    /**< 状态 vy 误差权重，默认 25 */
    float q_yaw;   /**< 状态 yaw 误差权重，默认 200 */
    float q_omega; /**< 状态 omega 误差权重，默认 10 */
    float r_vx;    /**< 输入 vx_cmd 权重，默认 1 */
    float r_vy;    /**< 输入 vy_cmd 权重，默认 1 */
    float r_omega; /**< 输入 omega_cmd 权重，默认 1 */

    float last_raw[3];    /**< 只读诊断：最近一次 step 限幅前指令 [vx,vy,omega] */
    uint8_t last_sat_mask; /**< 只读诊断：bit0=vx、bit1=vy、bit2=omega 被限幅；0=未饱和 */
} mecanum_lqr_t;

/**
 * @brief 用内置默认参数初始化控制器（dt/tau/K/kp/限幅/Q/R 全部就绪）。
 * @param ctrl 控制器实例；NULL 时安全返回。
 *
 * 不调用 DARE，直接把仿真验证过的默认 K 写入 ctrl->k；需要按新参数重算时调用
 * mecanum_lqr_compute_gain() 或对应 set_* 接口。
 */
void mecanum_lqr_init(mecanum_lqr_t *ctrl);

/**
 * @brief 执行一拍 LQR 控制（100 Hz 调用）。
 *
 * @param ctrl      已初始化的控制器。
 * @param mode      MECANUM_LQR_MODE_VELOCITY 或 MECANUM_LQR_MODE_POSITION。
 * @param x_ref     位置模式：世界系目标 x（m）；速度模式：忽略（但仍要求非 NULL）。
 * @param y_ref     位置模式：世界系目标 y（m）；速度模式：忽略（但仍要求非 NULL）。
 * @param yaw_ref   世界系目标航向（rad），两种模式都用于 yaw 保持；误差做 ±π 包裹。
 * @param vx_ff     车体系前馈 vx（m/s）。
 * @param vy_ff     车体系前馈 vy（m/s）。
 * @param pose      EKF 世界系位姿（m/m/rad）；速度模式只用 yaw，位置模式用 x/y/yaw。
 * @param vx        车体系实测/估计速度 vx（m/s）。
 * @param vy        车体系实测/估计速度 vy（m/s）。
 * @param omega     车体系实测/估计角速度 omega（rad/s）。
 * @param vx_cmd    输出：车体系 vx 指令（m/s），已限幅到 ±max_vx。
 * @param vy_cmd    输出：车体系 vy 指令（m/s），已限幅到 ±max_vy。
 * @param omega_cmd 输出：车体系 omega 指令（rad/s），已限幅到 ±max_omega。
 *
 * @return 0 成功；-1 参数错误（空指针、非法模式、非有限输入或控制器字段无效）。
 *         失败时会把非空的输出指针清零，并清除 last_raw/last_sat_mask。
 *
 * 语义：
 *   - 速度模式：参考 [vx_ref, vy_ref, yaw_ref, 0]，其中 vx_ref/vy_ref 直接取限幅后的
 *     vx_ff/vy_ff；x_ref/y_ref 完全不参与计算（可为任意值，含 NaN）。
 *   - 位置模式：e_b = R(-yaw)*(p_ref-p)，vx_ref/vy_ref = clamp(ff + kp*e_b)；
 *     再以 [vx_ref, vy_ref, yaw_ref, 0] 为平衡点做 LQR。
 *   - 输出为车体系速度指令，调用方按 Model/KF 的 X 型麦轮逆运动学转换为四轮转速。
 *   - 限幅只作用于最终指令与 vx_ref/vy_ref；last_raw 记录的是限幅前、供诊断的原始 u。
 */
int mecanum_lqr_step(mecanum_lqr_t *ctrl, mecanum_lqr_mode_t mode,
                     float x_ref, float y_ref, float yaw_ref,
                     float vx_ff, float vy_ff,
                     const mecanum_pose_t *pose,
                     float vx, float vy, float omega,
                     float *vx_cmd, float *vy_cmd, float *omega_cmd);

/**
 * @brief 按当前 dt/tau_v/tau_w/Q/R 用离散 DARE 重新计算 K。
 *
 * @param ctrl 控制器实例。
 * @return 0 成功；-1 参数无效或 DARE 未收敛（此时 ctrl->k 保持不变）。
 *
 * 说明：内部使用 double 精度定点迭代（通常数百次、上限 20000 次）求解 DARE，
 * 仅用于调参或实车辨识 tau 后重算；不要在 100 Hz 控制任务里每拍调用。
 * 默认参数下重算结果与 mecanum_lqr_init() 内置 K 一致（主机测试最大差 0）。
 */
int mecanum_lqr_compute_gain(mecanum_lqr_t *ctrl);

/**
 * @brief 修改 LQR 权重 Q/R 并立即重算 K。
 * @param ctrl 控制器实例。
 * @param q_vx/q_vy/q_yaw/q_omega 状态权重（必须 >0 且有限）。
 * @param r_vx/r_vy/r_omega 输入权重（必须 >0 且有限）。
 * @return 0 成功；-1 参数无效或 DARE 失败（失败时恢复原权重与 K）。
 */
int mecanum_lqr_set_weights(mecanum_lqr_t *ctrl,
                            float q_vx, float q_vy, float q_yaw, float q_omega,
                            float r_vx, float r_vy, float r_omega);

/**
 * @brief 修改执行器模型参数 dt/tau_v/tau_w 并立即重算 K。
 * @param ctrl 控制器实例。
 * @param dt 控制周期 s（>0）；应与实际调用周期一致。
 * @param tau_v 车体 x/y 速度一阶时间常数 s（>0）。
 * @param tau_w 车体角速度一阶时间常数 s（>0）。
 * @return 0 成功；-1 参数无效或 DARE 失败（失败时恢复原参数与 K）。
 */
int mecanum_lqr_set_plant(mecanum_lqr_t *ctrl, float dt, float tau_v, float tau_w);

/**
 * @brief 修改外环位置 P 增益（不触发 DARE）。
 * @param ctrl 控制器实例。
 * @param kp_x/kp_y 位置比例增益 1/s（必须 >=0 且有限；0 表示纯前馈）。
 * @return 0 成功；-1 参数无效（保持原值）。
 */
int mecanum_lqr_set_outer_gains(mecanum_lqr_t *ctrl, float kp_x, float kp_y);

/**
 * @brief 修改输出限幅（不触发 DARE）。
 * @param ctrl 控制器实例。
 * @param max_vx/max_vy/max_omega 正限幅值（必须 >0 且有限）。
 * @return 0 成功；-1 参数无效（保持原值）。
 */
int mecanum_lqr_set_limits(mecanum_lqr_t *ctrl,
                           float max_vx, float max_vy, float max_omega);

#ifdef __cplusplus
}
#endif

#endif /* MECANUM_LQR_H */
