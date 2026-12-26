#ifndef BOARD_IMU_H
#define BOARD_IMU_H

#include <stdint.h>

// HWT101 实时快照；USART2 任务写、Shell/控制任务读，互斥量内整块拷贝。
typedef struct
{
    float yaw_deg;
    float omega_dps;
    float omega_rad_s;
    uint32_t frames;
    uint32_t yaw_frames;
    uint32_t omega_frames;
    uint32_t checksum_errors;
    uint32_t last_frame_ms;
    uint8_t ready;
} Board_Imu_Snapshot_t;

void Board_Imu_Init(void);
void Board_Imu_RequestInit(void);
uint8_t Board_Imu_GetSnapshot(Board_Imu_Snapshot_t *out);

#endif /* BOARD_IMU_H */
