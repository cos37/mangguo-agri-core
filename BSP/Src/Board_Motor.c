// 四轮 Emm42 共享实例管理；不创建任务、不发周期命令。
#include "Board_Motor.h"
#include "Board_Can.h"
#include "Board_Config.h"
#include "can.h"
#include "FreeRTOS.h"
#include "task.h"
#include <math.h>
#include <string.h>

// 支持 0.5m/s 车体速度（约 642 电机 rpm）+ yaw 纠偏，留余量；供电板已升级。
#define BOARD_MOTOR_MAX_RPM       1500.0f
#define BOARD_MOTOR_ACK_MS        50U
#define BOARD_MOTOR_ACK_RETRY     3U
// 指令应答（Emm42 action ACK，非 CAN 链路 ACK）可选掩码。
// 2027-01-01 100Hz：用户关闭四轮动作应答以省 CAN；四轮均设为可选，避免 preflight
// 因没有 F6/02 回包失败。位置查询 0x36 的回报不受 Response 影响，EKF 仍要靠它。
#define BOARD_MOTOR_ACK_OPTIONAL_MASK \
    ((1U << BOARD_MOTOR_ID_FL) | (1U << BOARD_MOTOR_ID_FR) | \
     (1U << BOARD_MOTOR_ID_RL) | (1U << BOARD_MOTOR_ID_RR))

typedef struct
{
    uint8_t used;
    emm42_motor_t motor;
} Board_MotorSlot_t;

static Board_MotorSlot_t s_slots[BOARD_MOTOR_COUNT];

// 轮位 → CAN ID；3/4 号电机对调后：FL=1、FR=2、RR=4、RL=3。
static const uint8_t s_pos_id[BOARD_MOTOR_COUNT] =
{
    BOARD_MOTOR_ID_FL,
    BOARD_MOTOR_ID_FR,
    BOARD_MOTOR_ID_RR,
    BOARD_MOTOR_ID_RL
};

emm42_motor_t *Board_Motor_Find(uint8_t id)
{
    uint32_t i;

    for (i = 0U; i < BOARD_MOTOR_COUNT; i++)
    {
        if ((s_slots[i].used != 0U) && (s_slots[i].motor.id == id))
        {
            return &s_slots[i].motor;
        }
    }
    return NULL;
}

emm42_motor_t *Board_Motor_GetPosition(Board_Motor_Pos_t pos)
{
    if ((uint32_t)pos >= BOARD_MOTOR_COUNT)
    {
        return NULL;
    }
    return Board_Motor_Find(s_pos_id[pos]);
}

uint8_t Board_Motor_CanForId(uint8_t id)
{
    switch (id)
    {
    case BOARD_MOTOR_ID_FL:
        return BOARD_MOTOR_CAN_FL;
    case BOARD_MOTOR_ID_FR:
        return BOARD_MOTOR_CAN_FR;
    case BOARD_MOTOR_ID_RR:
        return BOARD_MOTOR_CAN_RR;
    case BOARD_MOTOR_ID_RL:
        return BOARD_MOTOR_CAN_RL;
    default:
        return 0U;
    }
}

int Board_Motor_Register(uint8_t id)
{
    CAN_HandleTypeDef *hcan;
    uint8_t bus;
    uint32_t i;

    if (id == 0U)
    {
        return -1;
    }
    if (Board_Motor_Find(id) != NULL)
    {
        return 0;
    }
    bus = Board_Motor_CanForId(id);
    if (bus == 0U)
    {
        return -1;
    }
    if (Board_Can_IsStarted(bus) == 0U)
    {
        return -1;
    }
    hcan = (bus == 2U) ? &hcan2 : &hcan1;
    for (i = 0U; i < BOARD_MOTOR_COUNT; i++)
    {
        if (s_slots[i].used == 0U)
        {
            break;
        }
    }
    if (i >= BOARD_MOTOR_COUNT)
    {
        return -1;
    }
    memset(&s_slots[i].motor, 0, sizeof(s_slots[i].motor));
    if (emm42_motor_init(&s_slots[i].motor, hcan, id) != 0)
    {
        return -1;
    }
    s_slots[i].used = 1U;
    return 0;
}

void Board_Motor_Init(void)
{
    uint32_t i;

    for (i = 0U; i < BOARD_MOTOR_COUNT; i++)
    {
        (void)Board_Motor_Register(s_pos_id[i]);
    }
}

uint8_t Board_Motor_Count(void)
{
    uint32_t i;
    uint8_t count = 0U;

    for (i = 0U; i < BOARD_MOTOR_COUNT; i++)
    {
        if (s_slots[i].used != 0U)
        {
            count++;
        }
    }
    return count;
}

// 四轮同步/使能接口。轮速顺序统一为 FL, FR, RL, RR（与 EKF/麦轮运动学一致）。
static const Board_Motor_Pos_t s_sync_pos[BOARD_MOTOR_COUNT] =
{
    BOARD_MOTOR_FL, BOARD_MOTOR_FR, BOARD_MOTOR_RL, BOARD_MOTOR_RR
};

static const float s_sync_sign[BOARD_MOTOR_COUNT] =
{
    BOARD_WHEEL_SIGN_FL, BOARD_WHEEL_SIGN_FR, BOARD_WHEEL_SIGN_RL, BOARD_WHEEL_SIGN_RR
};

// 同步触发数据：地址 00 + FF 66 + 校验（手册 6.5：广播触发所有已收到 sync=1 的电机）。
static const uint8_t s_sync_trigger_cmd[3] = {0xFFU, 0x66U, EMM42_CHECKSUM_BYTE};

static uint8_t Board_Motor_AckOptional(const emm42_motor_t *motor)
{
    if (motor == NULL)
    {
        return 0U;
    }
    return ((BOARD_MOTOR_ACK_OPTIONAL_MASK & (1UL << motor->id)) != 0UL) ? 1U : 0U;
}

static int Board_Motor_WaitAck(emm42_motor_t *motor)
{
    uint32_t start = HAL_GetTick();

    while ((HAL_GetTick() - start) < BOARD_MOTOR_ACK_MS)
    {
        emm42_motor_snapshot_t snap;
        emm42_motor_get_snapshot(motor, &snap);
        // 手册：成功返回 XX Fx 02 6B，条件不满足返回 XX Fx E2 6B；E2 不能当成功。
        if ((snap.ack_fresh != 0U) && (snap.last_cmd_status == 0x02U))
        {
            return 0;
        }
        vTaskDelay(pdMS_TO_TICKS(2U));
    }
    return -1;
}

int Board_Motor_StopAll(void)
{
    uint32_t i;
    uint32_t round;
    int rc = 0;

    // 立即停发送两遍，降低单帧丢失后电机继续转的概率。
    for (round = 0U; round < 2U; round++)
    {
        for (i = 0U; i < BOARD_MOTOR_COUNT; i++)
        {
            emm42_motor_t *motor = Board_Motor_GetPosition(s_sync_pos[i]);
            if ((motor == NULL) || (emm42_motor_stop(motor) != 0))
            {
                rc = -1;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(5U));
    }
    return rc;
}

int Board_Motor_EnableAll(uint8_t enable, uint8_t wait_ack)
{
    uint32_t i;
    int rc = 0;

    for (i = 0U; i < BOARD_MOTOR_COUNT; i++)
    {
        emm42_motor_t *motor = Board_Motor_GetPosition(s_sync_pos[i]);
        uint8_t ok = 0U;
        uint32_t attempt;

        if (motor == NULL)
        {
            rc = -1;
            break;
        }
        for (attempt = 0U; attempt < BOARD_MOTOR_ACK_RETRY; attempt++)
        {
            if (emm42_motor_set_enable(motor, (enable != 0U) ? 1U : 0U) != 0)
            {
                vTaskDelay(pdMS_TO_TICKS(5U));
                continue;
            }
            if ((wait_ack == 0U) || (Board_Motor_WaitAck(motor) == 0))
            {
                ok = 1U;
                break;
            }
        }
        if ((ok == 0U) && (Board_Motor_AckOptional(motor) != 0U))
        {
            ok = 1U;
        }
        if (ok == 0U)
        {
            rc = -1;
        }
    }
    return rc;
}

int Board_Motor_BroadcastSyncTrigger(void)
{
    emm42_motor_t *can1_motor = NULL;
    emm42_motor_t *can2_motor = NULL;
    uint32_t i;
    int rc = 0;

    // 每条总线各选一个已注册电机作为发送句柄：EXT ID 的地址字段为 0（广播），
    // 低 8 位为 00；实际帧由该电机所在的 hcan 发出。双 CAN 下必须两条总线都发，
    // 否则只会在一条总线上触发。
    for (i = 0U; i < BOARD_MOTOR_COUNT; i++)
    {
        emm42_motor_t *motor = Board_Motor_GetPosition(s_sync_pos[i]);

        if (motor == NULL)
        {
            continue;
        }
        if ((motor->hcan == &hcan1) && (can1_motor == NULL))
        {
            can1_motor = motor;
        }
        else if ((motor->hcan == &hcan2) && (can2_motor == NULL))
        {
            can2_motor = motor;
        }
    }
    if ((can1_motor == NULL) && (can2_motor == NULL))
    {
        return -1;
    }
    if (can1_motor != NULL)
    {
        if (emm42_motor_send_raw(can1_motor, 0x00U, s_sync_trigger_cmd,
                                  (uint8_t)sizeof(s_sync_trigger_cmd)) != 0)
        {
            rc = -1;
        }
    }
    if (can2_motor != NULL)
    {
        if (emm42_motor_send_raw(can2_motor, 0x00U, s_sync_trigger_cmd,
                                  (uint8_t)sizeof(s_sync_trigger_cmd)) != 0)
        {
            rc = -1;
        }
    }
    return rc;
}

int Board_Motor_SetWheelRpmStream(const float wheel_rpm[4], uint8_t acc)
{
    uint32_t i;
    emm42_motor_t *motors[BOARD_MOTOR_COUNT];
    uint16_t speeds[BOARD_MOTOR_COUNT];
    uint8_t dirs[BOARD_MOTOR_COUNT];

    if (wheel_rpm == NULL)
    {
        return -1;
    }
    for (i = 0U; i < BOARD_MOTOR_COUNT; i++)
    {
        float motor_rpm;

        motors[i] = Board_Motor_GetPosition(s_sync_pos[i]);
        if (motors[i] == NULL)
        {
            return -1;
        }
        if (!isfinite(wheel_rpm[i]))
        {
            return -1;
        }
        motor_rpm = wheel_rpm[i] * BOARD_GEAR_RATIO * s_sync_sign[i];
        if (fabsf(motor_rpm) > BOARD_MOTOR_MAX_RPM)
        {
            return -1;
        }
        speeds[i] = (uint16_t)(fabsf(motor_rpm) + 0.5f);
        dirs[i] = (motor_rpm < 0.0f) ? EMM42_DIR_CCW : EMM42_DIR_CW;
    }

    // 直接速度模式（sync=0）：每个电机收到即执行，不做 FF66 同步触发。
    for (i = 0U; i < BOARD_MOTOR_COUNT; i++)
    {
        if (emm42_motor_set_speed(motors[i], dirs[i], speeds[i], acc,
                                  EMM42_SYNC_DISABLE) != 0)
        {
            (void)Board_Motor_StopAll();
            return -1;
        }
    }
    return 0;
}

int Board_Motor_SetWheelRpmSync(const float wheel_rpm[4], uint8_t acc,
                                uint8_t wait_ack)
{
    uint32_t i;
    emm42_motor_t *motors[BOARD_MOTOR_COUNT];
    uint16_t speeds[BOARD_MOTOR_COUNT];
    uint8_t dirs[BOARD_MOTOR_COUNT];

    if (wheel_rpm == NULL)
    {
        return -1;
    }
    for (i = 0U; i < BOARD_MOTOR_COUNT; i++)
    {
        float motor_rpm;

        motors[i] = Board_Motor_GetPosition(s_sync_pos[i]);
        if (motors[i] == NULL)
        {
            return -1;
        }
        if (!isfinite(wheel_rpm[i]))
        {
            return -1;
        }
        // 轮端 rpm -> 电机轴 rpm，再按实车轮向符号取正/反。
        motor_rpm = wheel_rpm[i] * BOARD_GEAR_RATIO * s_sync_sign[i];
        if (fabsf(motor_rpm) > BOARD_MOTOR_MAX_RPM)
        {
            return -1;
        }
        speeds[i] = (uint16_t)(fabsf(motor_rpm) + 0.5f);
        dirs[i] = (motor_rpm < 0.0f) ? EMM42_DIR_CCW : EMM42_DIR_CW;
    }

    // 逐轮下发 sync=1 的速度并等 ACK；单帧丢失/应答超时就重发该轮。
    // ID2 action ACK 缺失但命令会执行（实测），重发 3 次后放行；其余轮必须 02。
    // 四轮都确认后每条总线各广播 FF 66 同步触发。
    for (i = 0U; i < BOARD_MOTOR_COUNT; i++)
    {
        uint8_t ok = 0U;
        uint32_t attempt;

        for (attempt = 0U; attempt < BOARD_MOTOR_ACK_RETRY; attempt++)
        {
            if (emm42_motor_set_speed(motors[i], dirs[i], speeds[i], acc,
                                      EMM42_SYNC_ENABLE) != 0)
            {
                vTaskDelay(pdMS_TO_TICKS(5U));
                continue;
            }
            if ((wait_ack == 0U) || (Board_Motor_WaitAck(motors[i]) == 0))
            {
                ok = 1U;
                break;
            }
            vTaskDelay(pdMS_TO_TICKS(5U));
        }
        if ((ok == 0U) && (Board_Motor_AckOptional(motors[i]) != 0U))
        {
            ok = 1U;
        }
        if (ok == 0U)
        {
            (void)Board_Motor_StopAll();
            return -1;
        }
    }

    // 双 CAN：每条总线各广播一次 FF 66（CAN1：ID1/ID3；CAN2：ID2/ID4）。
    // 另保留单独 addressed ID1：之前单 CAN 时广播曾漏 ID1，多一帧换取可靠起转；
    // 若后续确认广播稳定，可去掉这帧以严格按手册只发广播。
    // 2027-01-01: 实测只发广播时 ID1/FL 会漏触发（首段 1m 直接 YAW，yaw 偏 45°）；
    // 而“广播 + 单独 addressed ID1”又会让 FL 每拍被触发两次、其余轮一次，可能造成
    // 左右轮不同步/回程横向累积。改为四轮各发一次 addressed FF66（不用广播），
    // 每轮恰好触发一次；代价是四帧顺序发送（约 0.5ms 级 skew，但无漏触发/双触发）。
    for (i = 0U; i < BOARD_MOTOR_COUNT; i++)
    {
        if (emm42_motor_send_raw(motors[i], motors[i]->id, s_sync_trigger_cmd,
                                  (uint8_t)sizeof(s_sync_trigger_cmd)) != 0)
        {
            (void)Board_Motor_StopAll();
            return -1;
        }
    }
    return 0;
}
