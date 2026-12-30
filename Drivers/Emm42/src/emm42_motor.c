/**
 * @file emm42_motor.c
 * @brief Emm42 V5.0 CAN 协议实现与电机状态解析。
 */
#include "emm42_motor.h"
#include <string.h>

/* 固定容量注册表：不用动态内存，ISR 中可以直接遍历。 */
static emm42_motor_t *g_emm42_motors[EMM42_MAX_MOTORS];

/* ISR 只把匹配电机的原始帧放进这里，协议解析留给任务。 */
typedef struct
{
    CAN_HandleTypeDef *hcan;
    uint32_t ext_id;
    uint8_t dlc;
    uint8_t data[8];
} emm42_rx_frame_t;

static emm42_rx_frame_t g_emm42_rx_queue[EMM42_RX_QUEUE_SIZE];
static volatile uint16_t g_emm42_rx_head;
static volatile uint16_t g_emm42_rx_tail;
static volatile uint16_t g_emm42_rx_count;
static emm42_motor_rx_notify_t g_emm42_rx_notify;
static void *g_emm42_rx_notify_context;

/* TX 队列 + 状态机（2026-12-30 双 CAN：每总线独立队列）：
   - 发送命令只负责入队，并在入队后 kick 一次（emm42_tx_pump），绝不阻塞等邮箱；
   - 3 个 TX 邮箱发完后由 CAN TX 邮箱空中断回调 emm42_motor_tx_isr() 继续泵队列；
   - 队列为空时 ISR 直接返回，不留下“必须等下一次中断才触发”的卡死状态：
     下一次 enqueue 会再次 kick；
   - **每条 CAN 各自 128 帧**：CAN1 故障/bus-off 时不会堵住 CAN2 的查询与触发；
     之前的单一队列在 CAN1 mailbox 满时会队头阻塞，CAN2 一帧都发不出去。
   注意：TX 中断里要调用 HAL_CAN_AddTxMessage，因此 pump 在关中断临界区内
   完成“取队首 + 占邮箱”，避免任务与 ISR 同时抢 mailbox。 */
typedef struct
{
    emm42_motor_t *motor;
    CAN_HandleTypeDef *hcan;
    uint32_t ext_id;
    uint8_t dlc;
    uint8_t data[8];
} emm42_tx_frame_t;

typedef struct
{
    emm42_tx_frame_t frames[EMM42_TX_QUEUE_SIZE];
    volatile uint16_t head;
    volatile uint16_t tail;
    volatile uint16_t count;
} emm42_tx_bus_queue_t;

#define EMM42_TX_BUS_COUNT 2U

static emm42_tx_bus_queue_t g_emm42_txq[EMM42_TX_BUS_COUNT];
static volatile uint16_t g_emm42_tx_high_water;
static volatile uint32_t g_emm42_tx_full_count;
static volatile uint32_t g_emm42_tx_add_fail_count;
static volatile uint32_t g_emm42_tx_isr_calls;
static volatile uint32_t g_emm42_tx_pump_calls;

static uint32_t emm42_tx_bus_index(CAN_HandleTypeDef *hcan)
{
    // 双 CAN 工程：CAN1 使用队列 0，CAN2 使用队列 1；其它实例也归到 0。
    return ((hcan != NULL) && (hcan->Instance == CAN2)) ? 1U : 0U;
}

static void emm42_tx_pump(void);

static uint32_t emm42_enter_critical(void)
{
    uint32_t primask = __get_PRIMASK();
    __disable_irq();
    return primask;
}

static void emm42_exit_critical(uint32_t primask)
{
    __set_PRIMASK(primask);
}

static int emm42_rx_push(const emm42_rx_frame_t *frame)
{
    uint32_t primask = emm42_enter_critical();

    if (g_emm42_rx_count >= EMM42_RX_QUEUE_SIZE)
    {
        emm42_exit_critical(primask);
        return -1;
    }

    g_emm42_rx_queue[g_emm42_rx_head] = *frame;
    g_emm42_rx_head = (uint16_t)((g_emm42_rx_head + 1U) % EMM42_RX_QUEUE_SIZE);
    g_emm42_rx_count++;
    emm42_exit_critical(primask);
    return 0;
}

static int emm42_rx_pop(emm42_rx_frame_t *frame)
{
    uint32_t primask = emm42_enter_critical();

    if (g_emm42_rx_count == 0U)
    {
        emm42_exit_critical(primask);
        return 0;
    }

    *frame = g_emm42_rx_queue[g_emm42_rx_tail];
    g_emm42_rx_tail = (uint16_t)((g_emm42_rx_tail + 1U) % EMM42_RX_QUEUE_SIZE);
    g_emm42_rx_count--;
    emm42_exit_critical(primask);
    return 1;
}

static emm42_motor_t *emm42_find_motor(CAN_HandleTypeDef *hcan, uint8_t id)
{
    uint32_t i;

    for (i = 0U; i < EMM42_MAX_MOTORS; i++)
    {
        emm42_motor_t *motor = g_emm42_motors[i];
        if ((motor != NULL) && (motor->hcan == hcan) && (motor->id == id))
        {
            return motor;
        }
    }
    return NULL;
}

void emm42_motor_set_rx_notify(emm42_motor_rx_notify_t notify, void *context)
{
    uint32_t primask = emm42_enter_critical();

    g_emm42_rx_notify = notify;
    g_emm42_rx_notify_context = context;
    emm42_exit_critical(primask);
}

static void emm42_put_be16(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)(value >> 8);
    p[1] = (uint8_t)value;
}

static void emm42_put_be32(uint8_t *p, uint32_t value)
{
    p[0] = (uint8_t)(value >> 24);
    p[1] = (uint8_t)(value >> 16);
    p[2] = (uint8_t)(value >> 8);
    p[3] = (uint8_t)value;
}

static int32_t emm42_decode_s32(const uint8_t *p)
{
    uint32_t magnitude = ((uint32_t)p[1] << 24) |
                         ((uint32_t)p[2] << 16) |
                         ((uint32_t)p[3] << 8) |
                         (uint32_t)p[4];

    return (p[0] == 0x01U) ? -(int32_t)magnitude : (int32_t)magnitude;
}

static int32_t emm42_decode_s16(const uint8_t *p)
{
    uint16_t magnitude = (uint16_t)(((uint16_t)p[1] << 8) | p[2]);

    return (p[0] == 0x01U) ? -(int32_t)magnitude : (int32_t)magnitude;
}

/* 在任务/中断里通过关中断保护注册表；临界区只做指针操作。 */
int emm42_motor_init(emm42_motor_t *motor, CAN_HandleTypeDef *hcan, uint8_t id)
{
    uint32_t primask;
    int slot = -1;
    uint32_t i;

    if ((motor == NULL) || (hcan == NULL) || (id == 0U))
    {
        return -1;
    }

    primask = emm42_enter_critical();

    for (i = 0U; i < EMM42_MAX_MOTORS; i++)
    {
        emm42_motor_t *other = g_emm42_motors[i];
        if ((other != NULL) && (other != motor) &&
            (other->hcan == hcan) && (other->id == id))
        {
            emm42_exit_critical(primask);
            return -1;
        }
    }

    for (i = 0U; i < EMM42_MAX_MOTORS; i++)
    {
        if (g_emm42_motors[i] == motor)
        {
            slot = (int)i;
            break;
        }
    }
    if (slot < 0)
    {
        for (i = 0U; i < EMM42_MAX_MOTORS; i++)
        {
            if (g_emm42_motors[i] == NULL)
            {
                slot = (int)i;
                break;
            }
        }
    }
    if (slot < 0)
    {
        emm42_exit_critical(primask);
        return -1;
    }

    memset(motor, 0, sizeof(*motor));
    motor->hcan = hcan;
    motor->id = id;
    g_emm42_motors[slot] = motor;

    emm42_exit_critical(primask);
    return 0;
}

void emm42_motor_deinit(emm42_motor_t *motor)
{
    uint32_t primask;
    uint32_t i;

    if (motor == NULL)
    {
        return;
    }

    primask = emm42_enter_critical();
    for (i = 0U; i < EMM42_MAX_MOTORS; i++)
    {
        if (g_emm42_motors[i] == motor)
        {
            g_emm42_motors[i] = NULL;
        }
    }
    motor->hcan = NULL;
    motor->id = 0U;
    emm42_exit_critical(primask);
}

static int emm42_send_packet(emm42_motor_t *motor, uint32_t ext_id,
                             const uint8_t *data, uint8_t length)
{
    emm42_tx_frame_t *slot;
    emm42_tx_bus_queue_t *queue;
    uint32_t bus;
    uint32_t primask;
    uint16_t total;

    if ((motor == NULL) || (motor->hcan == NULL) || (data == NULL) ||
        (length == 0U) || (length > 8U))
    {
        return -1;
    }

    bus = emm42_tx_bus_index(motor->hcan);
    queue = &g_emm42_txq[bus];
    primask = emm42_enter_critical();
    if (queue->count >= EMM42_TX_QUEUE_SIZE)
    {
        g_emm42_tx_full_count++;
        emm42_exit_critical(primask);
        motor->tx_error_count++;
        return -1;
    }
    slot = &queue->frames[queue->head];
    slot->motor = motor;
    slot->hcan = motor->hcan;
    slot->ext_id = ext_id;
    slot->dlc = length;
    memcpy(slot->data, data, length);
    queue->head = (uint16_t)((queue->head + 1U) % EMM42_TX_QUEUE_SIZE);
    queue->count++;
    total = (uint16_t)(g_emm42_txq[0].count + g_emm42_txq[1].count);
    if (total > g_emm42_tx_high_water)
    {
        g_emm42_tx_high_water = total;
    }
    emm42_exit_critical(primask);

    /* kick：入队后立刻尝试占 mailbox。即使当前 3 个邮箱都满，之后 TX 空中断
       会继续泵；若队列被 ISR 排空且随后中断到来，下一次入队仍会重新 kick。 */
    emm42_tx_pump();
    return 0;
}

/* 每条总线各自从队首取帧并尽量填满空闲 TX 邮箱。任务上下文（enqueue kick）和
   TX 邮箱空中断上下文都会调用；一条总线空/满不影响另一条总线；不等待、不阻塞。 */
static void emm42_tx_pump(void)
{
    uint32_t bus;

    g_emm42_tx_pump_calls++;
    for (bus = 0U; bus < EMM42_TX_BUS_COUNT; bus++)
    {
        emm42_tx_bus_queue_t *queue = &g_emm42_txq[bus];

        for (;;)
        {
            emm42_tx_frame_t frame;
            CAN_TxHeaderTypeDef header = {0};
            uint32_t mailbox = 0U;
            uint32_t primask;
            HAL_StatusTypeDef status;

            primask = emm42_enter_critical();
            if (queue->count == 0U)
            {
                emm42_exit_critical(primask);
                break;
            }
            frame = queue->frames[queue->tail];
            if (HAL_CAN_GetTxMailboxesFreeLevel(frame.hcan) == 0U)
            {
                emm42_exit_critical(primask);
                break;
            }
            queue->tail = (uint16_t)((queue->tail + 1U) % EMM42_TX_QUEUE_SIZE);
            queue->count--;

            header.ExtId = frame.ext_id;
            header.IDE = CAN_ID_EXT;
            header.RTR = CAN_RTR_DATA;
            header.DLC = frame.dlc;
            header.TransmitGlobalTime = DISABLE;
            status = HAL_CAN_AddTxMessage(frame.hcan, &header, frame.data, &mailbox);
            if (status != HAL_OK)
            {
                g_emm42_tx_add_fail_count++;
                if (frame.motor != NULL)
                {
                    frame.motor->tx_error_count++;
                }
            }
            emm42_exit_critical(primask);
        }
    }
}

void emm42_motor_tx_isr(void)
{
    g_emm42_tx_isr_calls++;
    emm42_tx_pump();
}

void emm42_motor_get_tx_stats(emm42_tx_stats_t *out)
{
    uint32_t primask;

    if (out == NULL)
    {
        return;
    }
    primask = emm42_enter_critical();
    out->used = (uint16_t)(g_emm42_txq[0].count + g_emm42_txq[1].count);
    out->high_water = g_emm42_tx_high_water;
    out->queue_full = g_emm42_tx_full_count;
    out->add_fail = g_emm42_tx_add_fail_count;
    out->isr_calls = g_emm42_tx_isr_calls;
    out->pump_calls = g_emm42_tx_pump_calls;
    emm42_exit_critical(primask);
}

/* 把一个不含地址的命令拆包并通过 CAN 发出。 */
static int emm42_send_command_addr(emm42_motor_t *motor, uint8_t address,
                                   const uint8_t *command, uint8_t length)
{
    uint8_t sent = 0U;
    uint8_t packet = 0U;

    if ((motor == NULL) || (command == NULL) || (length < 2U))
    {
        return -1;
    }

    while (sent < length)
    {
        uint8_t tx_data[8] = {0};
        uint8_t tx_len;

        if (packet == 0U)
        {
            tx_len = (length > 8U) ? 8U : length;
            memcpy(tx_data, command, tx_len);
            sent = tx_len;
        }
        else
        {
            uint8_t remain = (uint8_t)(length - sent);
            if (remain > 7U)
            {
                remain = 7U;
            }
            tx_data[0] = command[0];
            memcpy(&tx_data[1], &command[sent], remain);
            tx_len = (uint8_t)(remain + 1U);
            sent = (uint8_t)(sent + remain);
        }

        if (emm42_send_packet(motor, ((uint32_t)address << 8) | packet,
                              tx_data, tx_len) != 0)
        {
            return -1;
        }
        packet++;
    }

    return 0;
}

int emm42_motor_send_raw(emm42_motor_t *motor, uint8_t address,
                         const uint8_t *command, uint8_t length)
{
    if ((motor == NULL) || (motor->hcan == NULL) || (command == NULL) ||
        (length < 2U))
    {
        return -1;
    }
    return emm42_send_command_addr(motor, address, command, length);
}

static void emm42_clear_ack(emm42_motor_t *motor)
{
    motor->ack_fresh = 0U;
    motor->last_cmd = 0U;
    motor->last_cmd_status = 0U;
}

static int emm42_send_action(emm42_motor_t *motor, const uint8_t *command,
                             uint8_t length)
{
    if (motor == NULL)
    {
        return -1;
    }
    emm42_clear_ack(motor);
    return emm42_send_command_addr(motor, motor->id, command, length);
}

static int emm42_send_query(emm42_motor_t *motor, uint8_t function)
{
    uint8_t command[2];

    if (motor == NULL)
    {
        return -1;
    }
    command[0] = function;
    command[1] = EMM42_CHECKSUM_BYTE;
    return emm42_send_command_addr(motor, motor->id, command, (uint8_t)sizeof(command));
}

int emm42_motor_set_enable(emm42_motor_t *motor, uint8_t enable)
{
    uint8_t command[5];
    int result;

    if (motor == NULL)
    {
        return -1;
    }
    command[0] = 0xF3U;
    command[1] = 0xABU;
    command[2] = (enable != 0U) ? 0x01U : 0x00U;
    command[3] = 0x00U;
    command[4] = EMM42_CHECKSUM_BYTE;

    result = emm42_send_action(motor, command, (uint8_t)sizeof(command));
    if (result == 0)
    {
        motor->is_enabled = (enable != 0U) ? 1U : 0U;
    }
    return result;
}

int emm42_motor_set_speed(emm42_motor_t *motor, uint8_t dir,
                          uint16_t speed_rpm, uint8_t acc, uint8_t sync)
{
    uint8_t command[7];

    if (motor == NULL)
    {
        return -1;
    }
    command[0] = 0xF6U;
    command[1] = (dir != 0U) ? EMM42_DIR_CCW : EMM42_DIR_CW;
    emm42_put_be16(&command[2], speed_rpm);
    command[4] = acc;
    command[5] = (sync != 0U) ? EMM42_SYNC_ENABLE : EMM42_SYNC_DISABLE;
    command[6] = EMM42_CHECKSUM_BYTE;

    return emm42_send_action(motor, command, (uint8_t)sizeof(command));
}

int emm42_motor_set_position(emm42_motor_t *motor, uint8_t dir,
                             uint16_t speed_rpm, uint8_t acc, uint32_t pulses,
                             uint8_t pos_mode, uint8_t sync)
{
    uint8_t command[12];

    if (motor == NULL)
    {
        return -1;
    }
    command[0] = 0xFDU;
    command[1] = (dir != 0U) ? EMM42_DIR_CCW : EMM42_DIR_CW;
    emm42_put_be16(&command[2], speed_rpm);
    command[4] = acc;
    emm42_put_be32(&command[5], pulses);
    command[9] = (pos_mode == EMM42_POS_ABSOLUTE) ? EMM42_POS_ABSOLUTE
                                                   : EMM42_POS_RELATIVE;
    command[10] = (sync != 0U) ? EMM42_SYNC_ENABLE : EMM42_SYNC_DISABLE;
    command[11] = EMM42_CHECKSUM_BYTE;

    return emm42_send_action(motor, command, (uint8_t)sizeof(command));
}

int emm42_motor_sync_trigger(emm42_motor_t *motor)
{
    uint8_t command[3];

    if (motor == NULL)
    {
        return -1;
    }
    command[0] = 0xFFU;
    command[1] = 0x66U;
    command[2] = EMM42_CHECKSUM_BYTE;

    emm42_clear_ack(motor);
    /* 多机同步命令用广播地址 0。 */
    return emm42_send_command_addr(motor, 0x00U, command, (uint8_t)sizeof(command));
}

int emm42_motor_stop(emm42_motor_t *motor)
{
    uint8_t command[4];

    if (motor == NULL)
    {
        return -1;
    }
    command[0] = 0xFEU;
    command[1] = 0x98U;
    command[2] = EMM42_SYNC_DISABLE;
    command[3] = EMM42_CHECKSUM_BYTE;

    return emm42_send_action(motor, command, (uint8_t)sizeof(command));
}

int emm42_motor_set_zero_point(emm42_motor_t *motor, uint8_t save)
{
    uint8_t command[4];

    if (motor == NULL)
    {
        return -1;
    }
    command[0] = 0x93U;
    command[1] = 0x88U;
    command[2] = (save != 0U) ? 0x01U : 0x00U;
    command[3] = EMM42_CHECKSUM_BYTE;

    return emm42_send_action(motor, command, (uint8_t)sizeof(command));
}

int emm42_motor_trigger_homing(emm42_motor_t *motor, uint8_t mode, uint8_t sync)
{
    uint8_t command[4];

    if (motor == NULL)
    {
        return -1;
    }
    command[0] = 0x9AU;
    command[1] = mode;
    command[2] = (sync != 0U) ? EMM42_SYNC_ENABLE : EMM42_SYNC_DISABLE;
    command[3] = EMM42_CHECKSUM_BYTE;

    return emm42_send_action(motor, command, (uint8_t)sizeof(command));
}

int emm42_motor_stop_homing(emm42_motor_t *motor)
{
    uint8_t command[3];

    if (motor == NULL)
    {
        return -1;
    }
    command[0] = 0x9CU;
    command[1] = 0x48U;
    command[2] = EMM42_CHECKSUM_BYTE;

    return emm42_send_action(motor, command, (uint8_t)sizeof(command));
}

int emm42_motor_encoder_calibrate(emm42_motor_t *motor)
{
    uint8_t command[3];

    if (motor == NULL)
    {
        return -1;
    }
    command[0] = 0x06U;
    command[1] = 0x45U;
    command[2] = EMM42_CHECKSUM_BYTE;

    return emm42_send_action(motor, command, (uint8_t)sizeof(command));
}

int emm42_motor_clear_position(emm42_motor_t *motor)
{
    uint8_t command[3];

    if (motor == NULL)
    {
        return -1;
    }
    command[0] = 0x0AU;
    command[1] = 0x6DU;
    command[2] = EMM42_CHECKSUM_BYTE;

    return emm42_send_action(motor, command, (uint8_t)sizeof(command));
}

int emm42_motor_release_stall_protection(emm42_motor_t *motor)
{
    uint8_t command[3];

    if (motor == NULL)
    {
        return -1;
    }
    command[0] = 0x0EU;
    command[1] = 0x52U;
    command[2] = EMM42_CHECKSUM_BYTE;

    return emm42_send_action(motor, command, (uint8_t)sizeof(command));
}

int emm42_motor_query_position(emm42_motor_t *motor)
{
    if (motor == NULL)
    {
        return -1;
    }
    motor->pos_fresh = 0U;
    return emm42_send_query(motor, 0x36U);
}

int emm42_motor_query_speed(emm42_motor_t *motor)
{
    if (motor == NULL)
    {
        return -1;
    }
    motor->speed_fresh = 0U;
    return emm42_send_query(motor, 0x35U);
}

int emm42_motor_query_status(emm42_motor_t *motor)
{
    if (motor == NULL)
    {
        return -1;
    }
    motor->status_fresh = 0U;
    return emm42_send_query(motor, 0x3AU);
}

int emm42_motor_query_homing_status(emm42_motor_t *motor)
{
    if (motor == NULL)
    {
        return -1;
    }
    motor->homing_fresh = 0U;
    return emm42_send_query(motor, 0x3BU);
}

int emm42_motor_query_voltage(emm42_motor_t *motor)
{
    if (motor == NULL)
    {
        return -1;
    }
    motor->voltage_fresh = 0U;
    return emm42_send_query(motor, 0x24U);
}

int emm42_motor_query_current(emm42_motor_t *motor)
{
    if (motor == NULL)
    {
        return -1;
    }
    motor->current_fresh = 0U;
    return emm42_send_query(motor, 0x27U);
}

int emm42_motor_query_encoder(emm42_motor_t *motor)
{
    if (motor == NULL)
    {
        return -1;
    }
    motor->encoder_fresh = 0U;
    return emm42_send_query(motor, 0x31U);
}

int emm42_motor_query_input_pulses(emm42_motor_t *motor)
{
    if (motor == NULL)
    {
        return -1;
    }
    motor->input_pulses_fresh = 0U;
    return emm42_send_query(motor, 0x32U);
}

int emm42_motor_query_target_position(emm42_motor_t *motor)
{
    if (motor == NULL)
    {
        return -1;
    }
    motor->target_position_fresh = 0U;
    return emm42_send_query(motor, 0x33U);
}

int emm42_motor_query_target_realtime(emm42_motor_t *motor)
{
    if (motor == NULL)
    {
        return -1;
    }
    motor->target_realtime_fresh = 0U;
    return emm42_send_query(motor, 0x34U);
}

int emm42_motor_query_position_error(emm42_motor_t *motor)
{
    if (motor == NULL)
    {
        return -1;
    }
    motor->position_error_fresh = 0U;
    return emm42_send_query(motor, 0x37U);
}

int emm42_motor_query_version(emm42_motor_t *motor)
{
    if (motor == NULL)
    {
        return -1;
    }
    motor->version_fresh = 0U;
    return emm42_send_query(motor, 0x1FU);
}

static int emm42_is_action_function(uint8_t function)
{
    switch (function)
    {
        case 0x06U:
        case 0x0AU:
        case 0x0EU:
        case 0x0FU:
        case 0x44U:
        case 0x46U:
        case 0x48U:
        case 0x4AU:
        case 0x4CU:
        case 0x4FU:
        case 0x84U:
        case 0x93U:
        case 0x9AU:
        case 0x9CU:
        case 0xAEU:
        case 0xF3U:
        case 0xF6U:
        case 0xF7U:
        case 0xFDU:
        case 0xFEU:
        case 0xFFU:
            return 1;
        default:
            return 0;
    }
}

static void emm42_parse_frame(emm42_motor_t *motor, const uint8_t *data, uint8_t length)
{
    uint8_t function;

    if (length == 0U)
    {
        motor->rx_error_count++;
        return;
    }

    function = data[0];

    if (function == 0x00U)
    {
        if (length >= 2U)
        {
            motor->last_cmd = 0U;
            motor->last_cmd_status = data[1];
            motor->ack_fresh = 1U;
        }
        else
        {
            motor->rx_error_count++;
        }
        return;
    }

    if (emm42_is_action_function(function))
    {
        if (length >= 2U)
        {
            motor->last_cmd = function;
            motor->last_cmd_status = data[1];
            motor->ack_fresh = 1U;
        }
        else
        {
            motor->rx_error_count++;
        }
        return;
    }

    switch (function)
    {
        case 0x36U: /* 实时位置 */
            if (length >= 6U)
            {
                motor->real_position = emm42_decode_s32(&data[1]);
                motor->pos_fresh = 1U;
            }
            else
            {
                motor->rx_error_count++;
            }
            break;

        case 0x35U: /* 实时转速 */
            if (length >= 4U)
            {
                motor->real_speed = emm42_decode_s16(&data[1]);
                motor->speed_fresh = 1U;
            }
            else
            {
                motor->rx_error_count++;
            }
            break;

        case 0x3AU: /* 电机状态 */
            if (length >= 2U)
            {
                motor->status = data[1];
                motor->is_enabled = (uint8_t)(data[1] & EMM42_STATUS_ENABLED);
                motor->status_fresh = 1U;
            }
            else
            {
                motor->rx_error_count++;
            }
            break;

        case 0x3BU: /* 回零状态 */
            if (length >= 2U)
            {
                motor->homing_status = data[1];
                motor->homing_fresh = 1U;
            }
            else
            {
                motor->rx_error_count++;
            }
            break;

        case 0x24U: /* 总线电压 */
            if (length >= 3U)
            {
                motor->bus_voltage_mv = (uint16_t)(((uint16_t)data[1] << 8) | data[2]);
                motor->voltage_fresh = 1U;
            }
            else
            {
                motor->rx_error_count++;
            }
            break;

        case 0x27U: /* 相电流 */
            if (length >= 3U)
            {
                motor->phase_current_ma = (uint16_t)(((uint16_t)data[1] << 8) | data[2]);
                motor->current_fresh = 1U;
            }
            else
            {
                motor->rx_error_count++;
            }
            break;

        case 0x31U: /* 编码器值 */
            if (length >= 3U)
            {
                motor->encoder = (uint16_t)(((uint16_t)data[1] << 8) | data[2]);
                motor->encoder_fresh = 1U;
            }
            else
            {
                motor->rx_error_count++;
            }
            break;

        case 0x32U: /* 输入脉冲数 */
            if (length >= 6U)
            {
                motor->input_pulses = emm42_decode_s32(&data[1]);
                motor->input_pulses_fresh = 1U;
            }
            else
            {
                motor->rx_error_count++;
            }
            break;

        case 0x33U: /* 目标位置 */
            if (length >= 6U)
            {
                motor->target_position = emm42_decode_s32(&data[1]);
                motor->target_position_fresh = 1U;
            }
            else
            {
                motor->rx_error_count++;
            }
            break;

        case 0x34U: /* 实时设定的目标位置 */
            if (length >= 6U)
            {
                motor->target_realtime = emm42_decode_s32(&data[1]);
                motor->target_realtime_fresh = 1U;
            }
            else
            {
                motor->rx_error_count++;
            }
            break;

        case 0x37U: /* 位置误差 */
            if (length >= 6U)
            {
                motor->position_error = emm42_decode_s32(&data[1]);
                motor->position_error_fresh = 1U;
            }
            else
            {
                motor->rx_error_count++;
            }
            break;

        case 0x1FU: /* 固件/硬件版本 */
            if (length >= 3U)
            {
                motor->fw_version = data[1];
                motor->hw_version = data[2];
                motor->version_fresh = 1U;
            }
            else
            {
                motor->rx_error_count++;
            }
            break;

        default:
            /* 其余长响应或未实现命令的响应保持忽略。 */
            break;
    }
}

void emm42_motor_process_rx(void)
{
    emm42_rx_frame_t frame;

    while (emm42_rx_pop(&frame) != 0)
    {
        uint32_t primask = emm42_enter_critical();
        emm42_motor_t *motor = emm42_find_motor(frame.hcan, (uint8_t)(frame.ext_id >> 8));

        if (motor != NULL)
        {
            motor->rx_count++;
            emm42_parse_frame(motor, frame.data, frame.dlc);
        }
        emm42_exit_critical(primask);
    }
}

void emm42_motor_can_rx_isr(CAN_HandleTypeDef *hcan)
{
    CAN_RxHeaderTypeDef header;
    uint8_t data[8];
    int enqueued = 0;

    if (hcan == NULL)
    {
        return;
    }

    while (HAL_CAN_GetRxFifoFillLevel(hcan, CAN_RX_FIFO0) > 0U)
    {
        uint8_t address;
        emm42_motor_t *motor;
        emm42_rx_frame_t frame;

        if (HAL_CAN_GetRxMessage(hcan, CAN_RX_FIFO0, &header, data) != HAL_OK)
        {
            break;
        }
        if ((header.IDE != CAN_ID_EXT) || (header.RTR != CAN_RTR_DATA))
        {
            continue;
        }

        address = (uint8_t)(header.ExtId >> 8);
        motor = emm42_find_motor(hcan, address);
        if (motor == NULL)
        {
            continue;
        }

        frame.hcan = hcan;
        frame.ext_id = header.ExtId;
        frame.dlc = (uint8_t)header.DLC;
        memcpy(frame.data, data, sizeof(frame.data));

        if (emm42_rx_push(&frame) == 0)
        {
            enqueued = 1;
        }
        else
        {
            motor->rx_drop_count++;
        }
    }

    if (enqueued != 0)
    {
        emm42_motor_rx_notify_t notify = g_emm42_rx_notify;
        void *context = g_emm42_rx_notify_context;
        if (notify != NULL)
        {
            notify(context);
        }
    }
}

void emm42_motor_get_snapshot(const emm42_motor_t *motor,
                              emm42_motor_snapshot_t *snapshot)
{
    uint32_t primask;

    if ((motor == NULL) || (snapshot == NULL))
    {
        return;
    }

    primask = emm42_enter_critical();
    snapshot->real_position = motor->real_position;
    snapshot->real_speed = motor->real_speed;
    snapshot->is_enabled = motor->is_enabled;
    snapshot->pos_fresh = motor->pos_fresh;
    snapshot->speed_fresh = motor->speed_fresh;
    snapshot->status = motor->status;
    snapshot->status_fresh = motor->status_fresh;
    snapshot->homing_status = motor->homing_status;
    snapshot->homing_fresh = motor->homing_fresh;
    snapshot->bus_voltage_mv = motor->bus_voltage_mv;
    snapshot->voltage_fresh = motor->voltage_fresh;
    snapshot->phase_current_ma = motor->phase_current_ma;
    snapshot->current_fresh = motor->current_fresh;
    snapshot->encoder = motor->encoder;
    snapshot->encoder_fresh = motor->encoder_fresh;
    snapshot->input_pulses = motor->input_pulses;
    snapshot->input_pulses_fresh = motor->input_pulses_fresh;
    snapshot->target_position = motor->target_position;
    snapshot->target_position_fresh = motor->target_position_fresh;
    snapshot->target_realtime = motor->target_realtime;
    snapshot->target_realtime_fresh = motor->target_realtime_fresh;
    snapshot->position_error = motor->position_error;
    snapshot->position_error_fresh = motor->position_error_fresh;
    snapshot->fw_version = motor->fw_version;
    snapshot->hw_version = motor->hw_version;
    snapshot->version_fresh = motor->version_fresh;
    snapshot->last_cmd = motor->last_cmd;
    snapshot->last_cmd_status = motor->last_cmd_status;
    snapshot->ack_fresh = motor->ack_fresh;
    snapshot->rx_count = motor->rx_count;
    snapshot->tx_error_count = motor->tx_error_count;
    snapshot->rx_error_count = motor->rx_error_count;
    snapshot->rx_drop_count = motor->rx_drop_count;
    emm42_exit_critical(primask);
}
