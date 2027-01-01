#ifndef BOARD_FLOW_H
#define BOARD_FLOW_H

#include "lc307.h"
#include <stdint.h>

// LC307 光流模块运行快照；任务写、Shell/控制任务读，均在互斥量内整块拷贝。
typedef struct
{
    lc307_data_t data;
    uint32_t frames;
    uint32_t checksum_errors;
    uint32_t format_errors;
    uint32_t invalid_frames;
    uint32_t config_attempts;
    uint32_t last_frame_ms;
    uint8_t ready;      // 串口/模块已完成初始化并收到过数据
    uint8_t valid;      // 最新一帧 quality != 0 且 ready

    // 光流原始累计诊断（只统计 valid 帧；`flow reset` 清零，不受重新初始化影响）：
    // 用来和 EKF 实际消费的 flow 增量对比，区分传感器饱和/读数偏小与 EKF 丢帧。
    uint32_t valid_frames;
    int32_t sum_x;      // sum(flow_x) 原始计数
    int32_t sum_y;      // sum(flow_y)
    int32_t max_abs_x;  // max(|flow_x|)
    int32_t max_abs_y;  // max(|flow_y|)
    uint32_t sum_timespan_us;  // sum(timespan_us) of valid frames
} Board_Flow_Snapshot_t;

void Board_Flow_Init(void);
void Board_Flow_RequestInit(void);
void Board_Flow_ResetStats(void);
uint8_t Board_Flow_GetSnapshot(Board_Flow_Snapshot_t *out);

#endif /* BOARD_FLOW_H */
