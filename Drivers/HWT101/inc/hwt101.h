/**
 * @file hwt101.h
 * @brief 维特智能 HWT101 单轴陀螺仪协议解析库。
 *
 * 数据格式（11 字节固定帧）：
 *   0x55 | type | data[8] | checksum
 *   type=0x53：角度包，yaw 原始值在 data[4..5]（有符号 16 位）
 *   type=0x52：角速度包，Wz 原始值在 data[4..5]（有符号 16 位）
 *   checksum 为前 10 字节累加和。
 *
 * 设计取舍：
 * - 本库只做字节流解析，不占用 HAL_UART 回调、不依赖 FreeRTOS，便于把 UART
 *   接收放在中断、DMA 或任务里。应用每次收到字节后调用 hwt101_parse_byte()，
 *   或对一段 DMA 数据调用 hwt101_parse_bytes()。
 * - 每个实例独立保存解析状态，可同时接多个串口上的 HWT101。
 * - yaw 单位为度（-180~180），omega_dps 单位为度/秒，另提供 rad/s getter。
 * - 解析器典型由任务调用；若其它任务也要读，调用方要用互斥量/快照保证一致。
 *   在 Cortex-M 上 32 位 float/uint32_t 的单次读取是原子的，但 yaw 与 omega
 *   来自不同帧，不保证同一时刻都来自同一帧。
 */
#ifndef HWT101_H
#define HWT101_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define HWT101_FRAME_LEN       11U
#define HWT101_HEADER          0x55U
#define HWT101_TYPE_ANGLE      0x53U
#define HWT101_TYPE_ANGULAR    0x52U

typedef struct hwt101
{
    uint8_t frame[HWT101_FRAME_LEN];
    uint8_t index;
    uint8_t state;

    volatile float yaw_deg;
    volatile float omega_dps;
    volatile uint8_t yaw_fresh;
    volatile uint8_t omega_fresh;
    volatile uint32_t frame_count;
    volatile uint32_t yaw_count;
    volatile uint32_t omega_count;
    volatile uint32_t checksum_error_count;
} hwt101_t;

void hwt101_init(hwt101_t *imu);

/* 每收到一个字节调用一次；返回 1 表示更新了 yaw 或 omega。 */
int hwt101_parse_byte(hwt101_t *imu, uint8_t byte);

/* 对连续收到的数据批量解析，返回解析到的 yaw/omega 帧数。 */
size_t hwt101_parse_bytes(hwt101_t *imu, const uint8_t *data, size_t length);

float hwt101_get_yaw_deg(const hwt101_t *imu);
float hwt101_get_omega_dps(const hwt101_t *imu);
float hwt101_get_omega_rad_s(const hwt101_t *imu);
void hwt101_clear_fresh(hwt101_t *imu);

#ifdef __cplusplus
}
#endif

#endif /* HWT101_H */
