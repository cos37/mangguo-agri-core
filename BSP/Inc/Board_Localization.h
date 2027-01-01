#ifndef BOARD_LOCALIZATION_H
#define BOARD_LOCALIZATION_H

#include <stdint.h>

// 50Hz 定位快照：3 状态位置 EKF（x,y,yaw；四轮里程计预测 + 光流位置观测 +
// HWT101 yaw）与纯里程计并排发布。
// 坐标：x 前、y 左、yaw 逆时针；单位 m / rad / rad/s。
// vx/vy 仅作为控制 D 项用的“里程计/光流估计速度”，不参与 EKF 位置积分。
typedef struct
{
    float x;
    float y;
    float yaw;
    float vx;
    float vy;
    float omega;

    float odom_x;
    float odom_y;
    float odom_yaw;

    float gyro_yaw;
    float gyro_omega;
    uint32_t gyro_age_ms;

    float wheel_mps[4];       // FL, FR, RL, RR（轮端，已做方向标定）
    int32_t wheel_pos[4];     // Emm42 电机位置计数（未除减速比）
    uint16_t current_ma[4];   // 电机相电流，用于后续堵转/打滑门控
    uint32_t updates;
    uint32_t missed;
    uint32_t last_update_ms;
    float dt;
    uint8_t enabled;
    uint8_t gyro_ok;
    uint8_t wheel_ok;
    uint8_t valid;
    // bit0..3 = FL, FR, RL, RR（ID 1,2,4,3），仅涉及位置查询，和动作 ACK 无关。
    uint8_t pos_fresh_mask;
    uint8_t pos_query_fail_mask;
    uint8_t extrapolated;         // 1 = missing wheel, position extrapolated from last valid velocity
    uint16_t extrap_ms;           // accumulated extrapolation time in this gap  // 上一拍位置查询返回失败的轮，不代表总线 TEC
    // 光流状态：flow_ok=本轮光流有效（ready/valid/age 合格）；flow_used=本轮实际作为位置观测。
    uint8_t flow_ok;
    uint8_t flow_used;
    uint8_t flow_age_ms;
    uint32_t flow_frames;
    // 光流消费诊断（EKF 启动/复位以来；不管 BOARD_FLOW_FUSION 开关都会累加）：
    // flow_proc_frames=EKF 任务实际读到的 valid 帧数（取最新帧）；flow_skipped_frames=
    // 两次读取之间被跳过的 valid 帧（>1 帧/拍，用于判断丢帧导致的累计偏小）；
    // flow_proc_time_us=这些帧的积分时间；flow_sum_fwd_m/left_m=EKF 计算的体坐标累计位移。
    uint32_t flow_proc_frames;
    uint32_t flow_skipped_frames;
    uint32_t flow_proc_time_us;
    float flow_sum_fwd_m;
    float flow_sum_left_m;
} Board_Localization_Snapshot_t;

void Board_Localization_Init(void);
void Board_Localization_RequestReset(void);
void Board_Localization_SetEnabled(uint8_t enable);
uint8_t Board_Localization_IsEnabled(void);
uint8_t Board_Localization_GetSnapshot(Board_Localization_Snapshot_t *out);

#endif /* BOARD_LOCALIZATION_H */
