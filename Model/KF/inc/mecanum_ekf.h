/**
 * @file    mecanum_ekf.h
 * @brief   X 型麦克纳姆轮里程计 + HWT101 陀螺仪的 6 状态 EKF（纯 C，无 HAL/RTOS）。
 *
 * 坐标系与约定（需要与实车安装/电机方向标定一致）：
 *   - 车体：x 向前，y 向左，yaw 逆时针为正（右手系，z 向上），单位 m / rad / rad/s。
 *   - 轮序：FL = 左前，FR = 右前，RL = 左后，RR = 右后；X 型（对角同型号）：
 *       FL、RR 为 A 型，FR、RL 为 B 型；电机正转 = 该轮向前滚动。
 *   - 逆运动学（K = track/2 + wheelbase/2）：
 *       FL = vx - vy - K*w
 *       FR = vx + vy + K*w
 *       RL = vx + vy - K*w
 *       RR = vx - vy + K*w
 *   - 正运动学：
 *       vx = (FL + FR + RL + RR) / 4
 *       vy = (-FL + FR + RL - RR) / 4
 *       w  = (-FL + FR - RL + RR) / (4K)
 *   - 电机轴 → 轮端：轮速 = 电机转速 / gear_ratio；轮位移 = 电机位置计数 /
 *     (counts_per_motor_rev * gear_ratio) * 2πR。
 *   - 若实车某个轮方向相反、或 HWT101 yaw 方向相反，在应用层做符号标定，
 *     不要改这里的标准 X 公式。
 *
 * EKF 状态：[x, y, yaw, vx, vy, omega]
 *   - 预测：x/y 由车体速度旋转到世界系；yaw 由 omega 积分；速度/角速度随机游走。
 *   - 轮速更新：odometry 得到的 [vx, vy, omega]（3 个标量测量）。
 *   - 陀螺仪更新：HWT101 的 omega 和 yaw（2 个标量测量，yaw 做 ±π 包裹）。
 *   - 不把陀螺仪 omega 当控制输入，而是作为测量；同时融合轮速 omega，
 *     这样陀螺仪/轮速任一路异常时另一路仍能约束 yaw/omega。
 *   - 轮速测量与陀螺仪 yaw 测量都来自 100 Hz 任务；默认参数见 .c。
 */
#ifndef MECANUM_EKF_H
#define MECANUM_EKF_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MECANUM_EKF_STATE_DIM 6U

/* 轮序索引 */
#define MECANUM_WHEEL_FL 0U
#define MECANUM_WHEEL_FR 1U
#define MECANUM_WHEEL_RL 2U
#define MECANUM_WHEEL_RR 3U
#define MECANUM_WHEEL_COUNT 4U

/* 状态索引 */
#define MECANUM_EKF_X 0U
#define MECANUM_EKF_Y 1U
#define MECANUM_EKF_YAW 2U
#define MECANUM_EKF_VX 3U
#define MECANUM_EKF_VY 4U
#define MECANUM_EKF_OMEGA 5U

typedef struct
{
    float track_m;               /* 左右轮中心距 */
    float wheelbase_m;           /* 前后轮中心距 */
    float wheel_radius_m;        /* 轮半径（有效滚动半径更好） */
    float gear_ratio;            /* 电机转数/轮转数，例 5.18 */
    float counts_per_motor_rev;  /* Emm42 编码器计数/电机圈，例 65536 */
} mecanum_params_t;

typedef struct
{
    float x;
    float y;
    float yaw;
} mecanum_pose_t;

typedef struct
{
    float x[MECANUM_EKF_STATE_DIM];
    float P[MECANUM_EKF_STATE_DIM][MECANUM_EKF_STATE_DIM];

    /* 过程噪声（方差率，乘 dt 后加到 Q 对角） */
    float q_pos;
    float q_yaw;
    float q_v;
    float q_omega;

    /* 测量噪声方差 */
    float r_wheel_v;
    float r_wheel_omega;
    float r_flow_v;        /* 光流车体系速度 [vx,vy] 方差 (m/s)^2 */
    float r_gyro_omega;
    float r_gyro_yaw;

    /* 光流新息门限（单位：sigma）；flow_rejects 便于诊断 */
    float flow_gate;
    uint32_t flow_rejects;
} mecanum_ekf_t;

/* --- 机械/运动学 --- */
float mecanum_counts_to_m(const mecanum_params_t *p, float motor_counts);
float mecanum_motor_rpm_to_wheel_mps(const mecanum_params_t *p, float motor_rpm);
float mecanum_wheel_mps_to_motor_rpm(const mecanum_params_t *p, float wheel_mps);

/* 轮速/轮位移正运动学：wheel 顺序 FL,FR,RL,RR。 */
void mecanum_forward(const mecanum_params_t *p,
                     const float wheel[4], float *vx, float *vy, float *omega);

/* 逆运动学：由车体速度求四轮线速度/位移速度。 */
void mecanum_inverse(const mecanum_params_t *p, float vx, float vy, float omega,
                     float wheel[4]);

/* 一轮的位移（轮端，m）→ 车体位移与 yaw 增量。 */
void mecanum_delta_to_body(const mecanum_params_t *p,
                           const float wheel_delta_m[4],
                           float *dx_body, float *dy_body, float *dyaw);

/* 把一轮轮端位移积分进里程计位姿（中点 yaw，yaw 包裹到 ±π）。 */
void mecanum_odom_step(const mecanum_params_t *p, mecanum_pose_t *pose,
                       const float wheel_delta_m[4]);

float mecanum_wrap_pi(float angle);

/* --- EKF --- */
void mecanum_ekf_init(mecanum_ekf_t *ekf);
void mecanum_ekf_reset(mecanum_ekf_t *ekf, float yaw0);
void mecanum_ekf_predict(mecanum_ekf_t *ekf, float dt);

/* 轮速测量：[vx, vy, omega]（m/s, rad/s）。 */
void mecanum_ekf_update_wheel(mecanum_ekf_t *ekf, float vx, float vy,
                              float omega);
/* 光流车体系速度测量：[vx, vy]（m/s），带 innovation gate。 */
void mecanum_ekf_update_flow(mecanum_ekf_t *ekf, float vx, float vy);

/* 陀螺仪测量：omega（rad/s）与 yaw（rad，±π 包裹）。 */
void mecanum_ekf_update_gyro(mecanum_ekf_t *ekf, float omega, float yaw);
/* 分步版本：只有 omega 或只有 yaw 时使用。 */
void mecanum_ekf_update_gyro_omega(mecanum_ekf_t *ekf, float omega);
void mecanum_ekf_update_gyro_yaw(mecanum_ekf_t *ekf, float yaw);

#ifdef __cplusplus
}
#endif

#endif /* MECANUM_EKF_H */
