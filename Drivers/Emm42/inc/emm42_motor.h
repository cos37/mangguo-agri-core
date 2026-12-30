/**
 * @file emm42_motor.h
 * @brief 张大头 Emm42 V5.0 闭环步进电机 CAN 驱动库。
 *
 * 设计取舍：
 * - 协议层与 CAN 外设启动分离。库只负责组帧、收发协议和电机状态；CAN 外设的
 *   时钟、引脚、过滤器、NVIC 由工程初始化。HAL CAN FIFO0 回调里调用
 *   emm42_motor_can_rx_isr()：ISR 只把匹配电机的原始帧放进固定容量队列；
 *   任务里调用 emm42_motor_process_rx() 才解析协议并更新电机状态。
 *   可用 emm42_motor_set_rx_notify() 注册 ISR 通知钩子（如任务通知）。
 * - CAN 使用扩展帧：ExtId = (地址 << 8) | 包序号，数据域不含地址字节。
 *   超过 8 字节的命令会拆成多个包，后续包以功能码开头。
 * - 校验字节默认固定为 0x6B（Emm42 出厂默认）。只有长响应的单帧部分会被解析，
 *   多帧配置读取命令不在此库解析范围内。
 * - 电机状态由 RX 任务更新；其它任务通过 emm42_motor_get_snapshot() 取一致副本。
 * - 发送先进入固定容量 TX 队列；入队时 kick 一次，之后由 CAN TX 邮箱空中断
 *   （HAL_CAN_TxMailboxXCompleteCallback → emm42_motor_tx_isr()）继续排空。
 *   命令函数不阻塞等邮箱；队列为空时 ISR 只返回，下一次入队会重新 kick。
 *   命令函数请在任务上下文调用，不要在 ISR 里调用。
 *
 * 电机地址 0 是广播地址；emm42_motor_init() 不允许 id=0。
 */
#ifndef EMM42_MOTOR_H
#define EMM42_MOTOR_H

#include "stm32f4xx_hal.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define EMM42_MAX_MOTORS        16U
#define EMM42_RX_QUEUE_SIZE     32U
// 每路 CAN 独立 128 帧：32 帧在 100Hz 全应答/高负载下可能被瞬间打满；
// 双 CAN 下不能共用单一队列（CAN1 满/bus-off 会队头阻塞 CAN2）。用 tx_stats
// 区分“队列满”与“AddTxMessage 失败/中断未及时接力”。
#define EMM42_TX_QUEUE_SIZE     128U
#define EMM42_CHECKSUM_BYTE     0x6BU

/* 方向：00 = CW，01 = CCW */
#define EMM42_DIR_CW            0x00U
#define EMM42_DIR_CCW           0x01U

/* 位置模式：00 = 相对位置，01 = 绝对位置（手册 Rev1.3 6.3.1） */
#define EMM42_POS_RELATIVE      0x00U
#define EMM42_POS_ABSOLUTE      0x01U

#define EMM42_SYNC_DISABLE      0x00U
#define EMM42_SYNC_ENABLE       0x01U

/* 回零模式：00 单圈就近，01 单圈方向，02 多圈无限位碰撞，03 多圈限位开关 */
#define EMM42_HOMING_NEAREST        0x00U
#define EMM42_HOMING_DIRECTIONAL    0x01U
#define EMM42_HOMING_SENSORLESS     0x02U
#define EMM42_HOMING_LIMIT_SWITCH   0x03U

/* 电机状态标志（命令 0x3A） */
#define EMM42_STATUS_ENABLED            0x01U
#define EMM42_STATUS_IN_POSITION        0x02U
#define EMM42_STATUS_STALL              0x04U
#define EMM42_STATUS_STALL_PROTECTED    0x08U

/* 回零状态标志（命令 0x3B） */
#define EMM42_HOMING_ENC_READY      0x01U
#define EMM42_HOMING_TABLE_READY    0x02U
#define EMM42_HOMING_BUSY           0x04U
#define EMM42_HOMING_FAILED         0x08U

typedef struct emm42_motor
{
    CAN_HandleTypeDef *hcan;
    uint8_t id;

    /* 运动状态（由 0x36 / 0x35 / 0x3A 回传更新） */
    volatile int32_t real_position;  /* 实时位置，65536 = 一圈 */
    volatile int32_t real_speed;     /* 实时转速，RPM */
    volatile uint8_t is_enabled;
    volatile uint8_t pos_fresh;
    volatile uint8_t speed_fresh;

    /* 扩展状态（手册 6.3.4 的读取命令回传） */
    volatile uint8_t status;          /* 0x3A 标志字节 */
    volatile uint8_t status_fresh;
    volatile uint8_t homing_status;   /* 0x3B 标志字节 */
    volatile uint8_t homing_fresh;
    volatile uint16_t bus_voltage_mv; /* 0x24，mV */
    volatile uint8_t voltage_fresh;
    volatile uint16_t phase_current_ma; /* 0x27，mA */
    volatile uint8_t current_fresh;
    volatile uint16_t encoder;        /* 0x31，0~65535 */
    volatile uint8_t encoder_fresh;
    volatile int32_t input_pulses;    /* 0x32 */
    volatile uint8_t input_pulses_fresh;
    volatile int32_t target_position; /* 0x33 */
    volatile uint8_t target_position_fresh;
    volatile int32_t target_realtime; /* 0x34 */
    volatile uint8_t target_realtime_fresh;
    volatile int32_t position_error;  /* 0x37 */
    volatile uint8_t position_error_fresh;
    volatile uint8_t fw_version;      /* 0x1F */
    volatile uint8_t hw_version;
    volatile uint8_t version_fresh;

    /* 动作命令应答 */
    volatile uint8_t last_cmd;
    volatile uint8_t last_cmd_status; /* 0x02 成功，0xE2 条件不满足，0xEE 错误 */
    volatile uint8_t ack_fresh;
    volatile uint32_t rx_count;
    volatile uint32_t tx_error_count;
    volatile uint32_t rx_error_count;
    volatile uint32_t rx_drop_count;
} emm42_motor_t;

typedef struct emm42_motor_snapshot
{
    int32_t real_position;
    int32_t real_speed;
    uint8_t is_enabled;
    uint8_t pos_fresh;
    uint8_t speed_fresh;
    uint8_t status;
    uint8_t status_fresh;
    uint8_t homing_status;
    uint8_t homing_fresh;
    uint16_t bus_voltage_mv;
    uint8_t voltage_fresh;
    uint16_t phase_current_ma;
    uint8_t current_fresh;
    uint16_t encoder;
    uint8_t encoder_fresh;
    int32_t input_pulses;
    uint8_t input_pulses_fresh;
    int32_t target_position;
    uint8_t target_position_fresh;
    int32_t target_realtime;
    uint8_t target_realtime_fresh;
    int32_t position_error;
    uint8_t position_error_fresh;
    uint8_t fw_version;
    uint8_t hw_version;
    uint8_t version_fresh;
    uint8_t last_cmd;
    uint8_t last_cmd_status;
    uint8_t ack_fresh;
    uint32_t rx_count;
    uint32_t tx_error_count;
    uint32_t rx_error_count;
    uint32_t rx_drop_count;
} emm42_motor_snapshot_t;

typedef void (*emm42_motor_rx_notify_t)(void *context);

int emm42_motor_init(emm42_motor_t *motor, CAN_HandleTypeDef *hcan, uint8_t id);
void emm42_motor_deinit(emm42_motor_t *motor);

/* 原始命令入口：command 包含功能码和最后一字节校验，不含地址。 */
int emm42_motor_send_raw(emm42_motor_t *motor, uint8_t address,
                         const uint8_t *command, uint8_t length);

int emm42_motor_set_enable(emm42_motor_t *motor, uint8_t enable);

/* speed_rpm 单位为 RPM；acc=0 表示不使用曲线加减速。 */
int emm42_motor_set_speed(emm42_motor_t *motor, uint8_t dir,
                          uint16_t speed_rpm, uint8_t acc, uint8_t sync);

/* pulses 为 32 位脉冲数；pos_mode 使用 EMM42_POS_RELATIVE/ABSOLUTE。 */
int emm42_motor_set_position(emm42_motor_t *motor, uint8_t dir,
                             uint16_t speed_rpm, uint8_t acc, uint32_t pulses,
                             uint8_t pos_mode, uint8_t sync);

/* 广播同步触发（地址 0x00），配合 sync=1 的速度/位置命令使用。 */
int emm42_motor_sync_trigger(emm42_motor_t *motor);
int emm42_motor_stop(emm42_motor_t *motor);

/* 原点回零相关命令（手册 6.3.2） */
int emm42_motor_set_zero_point(emm42_motor_t *motor, uint8_t save);
int emm42_motor_trigger_homing(emm42_motor_t *motor, uint8_t mode, uint8_t sync);
int emm42_motor_stop_homing(emm42_motor_t *motor);

/* 触发动作命令（手册 6.3.3） */
int emm42_motor_encoder_calibrate(emm42_motor_t *motor);
int emm42_motor_clear_position(emm42_motor_t *motor);
int emm42_motor_release_stall_protection(emm42_motor_t *motor);

/* 读取命令（手册 6.3.4），结果通过字段/快照异步返回。 */
int emm42_motor_query_position(emm42_motor_t *motor);
int emm42_motor_query_speed(emm42_motor_t *motor);
int emm42_motor_query_status(emm42_motor_t *motor);
int emm42_motor_query_homing_status(emm42_motor_t *motor);
int emm42_motor_query_voltage(emm42_motor_t *motor);
int emm42_motor_query_current(emm42_motor_t *motor);
int emm42_motor_query_encoder(emm42_motor_t *motor);
int emm42_motor_query_input_pulses(emm42_motor_t *motor);
int emm42_motor_query_target_position(emm42_motor_t *motor);
int emm42_motor_query_target_realtime(emm42_motor_t *motor);
int emm42_motor_query_position_error(emm42_motor_t *motor);
int emm42_motor_query_version(emm42_motor_t *motor);

/* 在 HAL_CAN_RxFifo0MsgPendingCallback() 的 ISR 上下文调用，只负责入队。 */
void emm42_motor_can_rx_isr(CAN_HandleTypeDef *hcan);

/* 在任务上下文调用，解析队列里的原始帧并更新电机状态。 */
void emm42_motor_process_rx(void);

/* 在 HAL_CAN_TxMailbox0/1/2CompleteCallback() 的 ISR 上下文调用：
   该中断说明 TX 邮箱刚空出来，继续从 TX 队列取帧发送。
   队列为空时直接返回；下一次入队会重新 kick，不会把发送卡死。 */
void emm42_motor_tx_isr(void);

/* TX 队列/中断诊断：used/high_water/queue_full/add_fail/isr_calls/pump_calls。
   txerr 只是总和；这里能区分“32/128 帧队列满”与“HAL_CAN_AddTxMessage 失败”，
   以及 TX 邮箱空中断是否在及时接力。 */
typedef struct
{
    uint16_t used;
    uint16_t high_water;
    uint32_t queue_full;
    uint32_t add_fail;
    uint32_t isr_calls;
    uint32_t pump_calls;
} emm42_tx_stats_t;

void emm42_motor_get_tx_stats(emm42_tx_stats_t *out);

/* 可选：ISR 入队后调用该钩子。钩子内应使用 FromISR API；传 NULL 取消通知。 */
void emm42_motor_set_rx_notify(emm42_motor_rx_notify_t notify, void *context);

/* 关中断拷贝一份快照；其它任务读状态时使用它，避免读取到半更新状态。 */
void emm42_motor_get_snapshot(const emm42_motor_t *motor,
                              emm42_motor_snapshot_t *snapshot);

#ifdef __cplusplus
}
#endif

#endif /* EMM42_MOTOR_H */
