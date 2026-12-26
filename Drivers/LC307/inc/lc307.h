/**
 * @file    lc307.h
 * @brief   优象 / WHEELTEC LC307 光流模块协议解析与配置命令库。
 *
 * 数据帧（14 字节，模块配置完成后约 50 Hz 主动输出，UART 19200 8N1）：
 *   [0]      0xFE 帧头
 *   [1]      0x0A 负载长度（固定）
 *   [2..3]   flow_x_integral，int16，小端；单位见下
 *   [4..5]   flow_y_integral，int16，小端
 *   [6..7]   integration_timespan，uint16，us（实测约 20000）
 *   [8..9]   ground_distance，uint16，预留（实测固定 999，不代表高度）
 *   [10]     valid / quality：0 表示本帧无效，实测有效值 0xF5(245)
 *   [11]     version
 *   [12]     XOR：字节 [2..11] 共 10 个字节异或
 *   [13]     0x55 帧尾
 *
 * 设计取舍：
 * - 本库只做字节流解析和配置命令构造，不占用 HAL_UART 回调、不依赖 FreeRTOS，
 *   也不做动态内存分配；串口绑定、发送配置和任务调度由应用层负责。
 * - 每个 lc307_t 实例独立保存解析状态，可同时接多个串口上的 LC307。
 * - 原始值到角速度：raw / 200 = rad/s；实际水平速度 = 角速度 × 离地高度(m)。
 *   模块本身不测高度，ground_distance 字段只是预留，不能当高度用。
 * - 坐标系/安装方向不同会导致 X/Y 符号和交换关系不同；库不擅自取反，
 *   应用在标定后按安装方向处理。
 * - 解析器应在任务上下文调用；若多个任务读快照，调用方用互斥量整块拷贝。
 */
#ifndef LC307_H
#define LC307_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define LC307_FRAME_LEN             14U
#define LC307_HEADER                0xFEU
#define LC307_LENGTH                0x0AU
#define LC307_TAIL                  0x55U
#define LC307_CHECKSUM_FIRST        2U
#define LC307_CHECKSUM_INDEX        12U

#define LC307_FLOW_COUNTS_PER_RAD_S 200.0f

#define LC307_CONFIG_PAIR_COUNT     162U
#define LC307_START_CMD_LEN         7U
#define LC307_REG_CMD_LEN           5U
#define LC307_CMD_END               0xDDU

/** 一帧 LC307 光流数据。 */
typedef struct
{
    int16_t flow_x;             /* X 方向光流原始值 */
    int16_t flow_y;             /* Y 方向光流原始值 */
    uint16_t timespan_us;       /* 积分时间，us */
    uint16_t ground_distance;   /* 模块预留字段（实测 999），不是离地高度 */
    uint8_t quality;            /* 0 无效，有效时约 0xF5；保留原始字节 */
    uint8_t version;            /* 模块版本 */
    uint8_t valid;              /* quality != 0 */
    float flow_x_rad_s;         /* flow_x / 200，rad/s */
    float flow_y_rad_s;         /* flow_y / 200，rad/s */
} lc307_data_t;

/** 独立解析器实例。 */
typedef struct lc307
{
    uint8_t frame[LC307_FRAME_LEN];
    uint8_t index;
    uint8_t state;

    lc307_data_t data;
    volatile uint8_t fresh;             /* 收到新帧后置 1，lc307_clear_fresh 清 0 */
    volatile uint32_t frame_count;      /* 通过校验的帧数（含 quality=0） */
    volatile uint32_t invalid_count;    /* 通过校验但 quality=0 的帧数 */
    volatile uint32_t checksum_errors;  /* XOR 校验失败 */
    volatile uint32_t format_errors;    /* 长度/帧尾/帧头错误 */
} lc307_t;

void lc307_init(lc307_t *flow);

/* 每收到一个字节调用一次；返回 1 表示完成一帧（可能 quality=0，需看 data.valid）。 */
int lc307_parse_byte(lc307_t *flow, uint8_t byte);

/* 对连续字节批量解析，返回完成的帧数（含 quality=0 的帧）。 */
size_t lc307_parse_bytes(lc307_t *flow, const uint8_t *data, size_t length);

/* 拷贝最新一帧到 out，返回 1 表示当前帧 valid；out 可为 NULL。 */
int lc307_get_data(const lc307_t *flow, lc307_data_t *out);
void lc307_clear_fresh(lc307_t *flow);

/* 原始光流换算为水平速度（m/s）：rad/s × height_m；返回 1 表示数据有效。 */
int lc307_data_to_velocity(const lc307_data_t *data, float height_m,
                           float *vx_m_s, float *vy_m_s);

/* --- 上电配置命令（模块上电后需按顺序 0xAA、0xAB、0xBB×162、0xDD 配置） --- */
const uint8_t *lc307_get_config_table(size_t *pair_count);
size_t lc307_build_start_command(uint8_t out[LC307_START_CMD_LEN]);
size_t lc307_build_register_command(uint8_t addr, uint8_t value,
                                    uint8_t out[LC307_REG_CMD_LEN]);

#ifdef __cplusplus
}
#endif

#endif /* LC307_H */
