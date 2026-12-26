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
} Board_Flow_Snapshot_t;

void Board_Flow_Init(void);
void Board_Flow_RequestInit(void);
uint8_t Board_Flow_GetSnapshot(Board_Flow_Snapshot_t *out);

#endif /* BOARD_FLOW_H */
