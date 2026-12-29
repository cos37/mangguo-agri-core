#ifndef BOARD_LOCALIZATION_H
#define BOARD_LOCALIZATION_H

#include <stdint.h>

// 50Hz 定位快照：EKF（陀螺仪 + 四轮里程计）与纯里程计并排发布。
// 坐标：x 前、y 左、yaw 逆时针；单位 m / rad / rad/s。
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
    uint8_t pos_query_fail_mask;  // 上一拍位置查询返回失败的轮，不代表总线 TEC
} Board_Localization_Snapshot_t;

void Board_Localization_Init(void);
void Board_Localization_RequestReset(void);
void Board_Localization_SetEnabled(uint8_t enable);
uint8_t Board_Localization_IsEnabled(void);
uint8_t Board_Localization_GetSnapshot(Board_Localization_Snapshot_t *out);

#endif /* BOARD_LOCALIZATION_H */
