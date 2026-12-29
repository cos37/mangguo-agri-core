// Deliver one simulated fast reply inside the query call. The published positions
// must still be the ones whose pos_fresh flags the task checked before that call.
#include "Board_Localization.h"
#include "Board_Motor.h"
#include "Board_Imu.h"
#include "task.h"
#include <setjmp.h>
#include <stdio.h>

static HostTask ekf;
static jmp_buf finished;
static unsigned cycle, reads;
static emm42_motor_t motors[4];

uint32_t HAL_GetTick(void) { return cycle * 20U; }
BaseType_t host_create(HostTask fn, const char *name, TaskHandle_t *handle)
{
    (void)name; (void)handle;
    ekf = fn;
    return pdPASS;
}
uint8_t Board_Imu_GetSnapshot(Board_Imu_Snapshot_t *out) { (void)out; return 0; }
emm42_motor_t *Board_Motor_GetPosition(Board_Motor_Pos_t pos) { return &motors[pos]; }
void emm42_motor_get_snapshot(const emm42_motor_t *m, emm42_motor_snapshot_t *s)
{
    reads++;
    s->real_position = m->real_position;
    s->pos_fresh = m->pos_fresh;
}
int emm42_motor_query_current(emm42_motor_t *m) { (void)m; return 0; }
int emm42_motor_query_position(emm42_motor_t *m)
{
    m->pos_fresh = 0;
    if (cycle == 2 && m == &motors[BOARD_MOTOR_RL]) return -1;
    if (m == &motors[BOARD_MOTOR_FL]) {
        m->real_position = 9999;
        m->pos_fresh = 1;
    }
    return 0;
}

void vTaskDelayUntil(TickType_t *last, uint32_t ms)
{
    Board_Localization_Snapshot_t s;
    *last += ms;
    if (cycle > 0) {
        assert(Board_Localization_GetSnapshot(&s));
        printf("tick=%u first=%ld reads=%u\n", cycle, (long)s.wheel_pos[0], reads);
        assert(s.wheel_pos[0] == (int32_t)cycle * 100 && reads == 4);
        assert(s.valid && s.enabled && s.last_update_ms == HAL_GetTick());
        assert(s.wheel_pos[2] == (int32_t)cycle * 100 + BOARD_MOTOR_RL);
        if (cycle == 3) {
            assert(!s.wheel_ok && s.missed == 1 && s.pos_fresh_mask == 0x09);
            assert(s.pos_query_fail_mask == 0x04);
        } else {
            assert(s.wheel_ok && s.pos_fresh_mask == 0x0F && !s.pos_query_fail_mask);
        }
        if (cycle == 4) {
            assert(s.updates == 3 && s.missed == 1);
            longjmp(finished, 1);
        }
    }
    cycle++;
    reads = 0;
    for (int i = 0; i < 4; i++) {
        motors[i].real_position = (int32_t)cycle * 100 + i;
        motors[i].pos_fresh = 1;
    }
    if (cycle == 3) {
        motors[BOARD_MOTOR_FR].pos_fresh = 0;
        motors[BOARD_MOTOR_RL].pos_fresh = 0;
    }
}

int main(void)
{
    Board_Localization_Init();
    Board_Localization_SetEnabled(1);
    if (setjmp(finished) == 0) ekf(NULL);
    printf("localization: PASS\n");
    return 0;
}
