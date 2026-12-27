// 四轮 Emm42 共享实例管理；不创建任务、不发周期命令。
#include "Board_Motor.h"
#include "Board_Can.h"
#include "Board_Config.h"
#include "can.h"
#include <string.h>

typedef struct
{
    uint8_t used;
    emm42_motor_t motor;
} Board_MotorSlot_t;

static Board_MotorSlot_t s_slots[BOARD_MOTOR_COUNT];

// 轮位 → CAN ID；默认 FL=1、FR=2、RR=3、RL=4。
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

int Board_Motor_Register(uint8_t id)
{
    uint32_t i;

    if (id == 0U)
    {
        return -1;
    }
    if (Board_Motor_Find(id) != NULL)
    {
        return 0;
    }
    if (Board_Can1_IsStarted() == 0U)
    {
        return -1;
    }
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
    if (emm42_motor_init(&s_slots[i].motor, &hcan1, id) != 0)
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
