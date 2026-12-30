#ifndef MECANUM_POS_EKF_H
#define MECANUM_POS_EKF_H

#include <stdint.h>

/*
 * 3 状态位置 EKF（2026-12-30）：x = [x, y, yaw]。
 *
 * 与旧的 6 状态 mecanum_ekf 不同：
 *   - 不再把 vx/vy/omega 作为 EKF 状态，位置不再用旧速度积分；
 *   - 预测用四轮里程计的位置增量（车体系 dx/dy）转到世界系；缺轮时 dx=dy=0，
 *     位置保持，不会因为旧速度残留而漂移；
 *   - 光流计提供“位置增量”观测：x_meas = x_before + flow_delta_world；
 *     光流无效/过期/没有新帧时不更新，只用 odom 预测；
 *   - yaw 用 HWT101 的 omega 预测、yaw 观测修正；陀螺仪异常时只靠 odom 预测。
 *
 * 光流尺度 conversion 在 Board_Localization 完成（高度 6.164cm）：
 *   dx_body = flow_x_rad_s * height * timespan_s
 */

#define MECANUM_POS_EKF_DIM 3U
#define MECANUM_POS_EKF_X   0U
#define MECANUM_POS_EKF_Y   1U
#define MECANUM_POS_EKF_YAW 2U

typedef struct
{
    float x[MECANUM_POS_EKF_DIM];
    float P[MECANUM_POS_EKF_DIM][MECANUM_POS_EKF_DIM];

    float q_pos;          // 位置过程噪声（每步方差）
    float q_yaw;          // yaw 过程噪声
    float r_flow_pos;     // 光流位置增量观测噪声（m^2）
    float r_gyro_yaw;     // 陀螺仪 yaw 观测噪声（rad^2）
} mecanum_pos_ekf_t;

void mecanum_pos_ekf_init(mecanum_pos_ekf_t *ekf);
void mecanum_pos_ekf_reset(mecanum_pos_ekf_t *ekf, float yaw0);

/* 预测：dx_body/dy_body = 本轮四轮里程计在车体系的位置增量（m），没有有效里程计时传 0。
 * omega = HWT101 角速度（rad/s）；dt = 本轮周期（s）。 */
void mecanum_pos_ekf_predict(mecanum_pos_ekf_t *ekf, float dx_body,
                             float dy_body, float omega, float dt);

/* 光流位置观测：x_meas/y_meas 是“本轮起点位置 + 光流位置增量”的世界系绝对位置。 */
void mecanum_pos_ekf_update_flow(mecanum_pos_ekf_t *ekf, float x_meas,
                                 float y_meas);

/* 陀螺仪 yaw 观测（rad，±pi）。 */
void mecanum_pos_ekf_update_yaw(mecanum_pos_ekf_t *ekf, float yaw_meas);

#endif /* MECANUM_POS_EKF_H */
