// Run the real square-test and controller tasks against deterministic position samples.
// No board, serial link or CAN hardware is accessed.
#include "Board_Control.h"
#include "Board_ControlTest.h"
#include "Board_Localization.h"
#include "Board_Motor.h"
#include "task.h"
#include <setjmp.h>
#include <stdio.h>
#include <string.h>

enum Fault { CLEAN, START_MISS, PREFLIGHT_MISS, SHORT_GAP, LONG_GAP, READ_FAIL, INVALID };
static enum Fault fault;
static uint32_t now, leg, reads, ticks, enables;
static HostTask ctrl, square;
static jmp_buf stopped;
static int driving, enabled;
static Board_Localization_Snapshot_t loc;

uint32_t HAL_GetTick(void) { return now; }
uint8_t Board_Localization_IsEnabled(void) { return 1; }
uint8_t Board_Localization_GetSnapshot(Board_Localization_Snapshot_t *out)
{
    *out = loc;
    if (leg != 3) return 1;
    if (!driving) {
        reads++;
        if ((fault == START_MISS && reads == 1) ||
            (fault == PREFLIGHT_MISS && reads == 2)) {
            out->wheel_ok = 0;
            out->pos_fresh_mask = 0x0B;
            out->missed++;
        }
    } else {
        if (fault == READ_FAIL) return 0;
        if (fault == INVALID) out->valid = 0;
    }
    return 1;
}

BaseType_t host_create(HostTask fn, const char *name, TaskHandle_t *handle)
{
    if (strcmp(name, "ctrl") == 0) ctrl = fn;
    else square = fn;
    *handle = (void *)1;
    return pdPASS;
}
void vTaskDelete(TaskHandle_t handle) { (void)handle; }
int Board_Motor_EnableAll(uint8_t on, uint8_t wait)
{
    (void)wait;
    enables += on;
    enabled = on;
    return 0;
}
int Board_Motor_StopAll(void) { return 0; }
int Board_Motor_SetWheelRpmSync(const float rpm[4], uint8_t acc, uint8_t wait)
{
    (void)rpm; (void)acc; (void)wait;
    assert(enabled);
    return 0;
}
emm42_motor_t *Board_Motor_GetPosition(Board_Motor_Pos_t pos) { (void)pos; return NULL; }
int emm42_motor_query_voltage(emm42_motor_t *m) { (void)m; return 0; }
void emm42_motor_get_snapshot(const emm42_motor_t *m, emm42_motor_snapshot_t *s)
{
    (void)m; (void)s;
    assert(0);
}

void vTaskDelay(uint32_t ms)
{
    Board_Control_Status_t st;
    if (!driving) {
        now += ms;
        if (ms == 120) {
            leg++;
            if (leg == 3 && fault == LONG_GAP) now = UINT32_MAX - 219U;
        }
        if (!Board_Control_IsActive()) return;
        // Simulate the higher-priority controller through its next stop.
        driving = 1;
        ticks = 0;
        if (setjmp(stopped) == 0) ctrl(NULL);
        driving = 0;
        return;
    }
    if (!Board_Control_IsActive()) longjmp(stopped, 1);
    assert(ms == 20 && ticks < 100);
    ticks++;
    now += ms;
    assert(Board_Control_GetStatus(&st));
    loc.last_update_ms = now - 3;
    loc.updates++;
    loc.wheel_ok = 1;
    loc.pos_fresh_mask = 0x0F;
    // Keep the target distant until the simulated dropout is over.
    if (leg == 3 && (fault == LONG_GAP || (fault == SHORT_GAP && ticks <= 25))) {
        loc.wheel_ok = 0;
        loc.pos_fresh_mask = 0x0D;
        loc.missed++;
    } else {
        loc.x = st.x_ref - 0.005f;
        loc.y = st.y_ref - 0.006f;
    }
}

static void run(enum Fault f)
{
    Board_ControlTest_Result_t result;
    Board_Control_Status_t st;
    fault = f;
    now = 100;
    enables = leg = reads = 0;
    memset(&loc, 0, sizeof(loc));
    loc.valid = loc.enabled = loc.wheel_ok = 1;
    loc.pos_fresh_mask = 0x0F;
    assert(Board_ControlTest_Start(1, 0.3f, 60000) == 0);
    square(NULL);
    assert(Board_ControlTest_GetResult(&result) && result.done);
    assert(Board_Control_GetStatus(&st) && !st.active && !enabled);
    printf("case=%u legs=%u enables=%u fail=%d ctrl=%u\n",
           (unsigned)f, result.legs_done, (unsigned)enables, result.fail_reason, st.reason);
    if (f == CLEAN || f == SHORT_GAP) {
        assert(!result.failed && result.legs_done == 4 && enables == 4);
    } else {
        assert(result.failed && result.legs_done == 3 && result.fail_leg == 3);
        assert(result.fail_reason == BOARD_CONTROL_REASON_EKF);
        assert(enables == ((f == START_MISS || f == PREFLIGHT_MISS) ? 3U : 4U));
    }
    Board_Control_Trace_t rows[BOARD_CONTROL_TRACE_DEPTH];
    const uint32_t n = Board_Control_GetTrace(rows, BOARD_CONTROL_TRACE_DEPTH);
    assert(n == BOARD_CONTROL_TRACE_DEPTH);
    const Board_Control_Trace_t *r = &rows[n - 1];
    assert(r->rejected == result.failed);
    if (result.failed) assert(st.reason == BOARD_CONTROL_REASON_EKF);
    if (f == START_MISS || f == PREFLIGHT_MISS) {
        assert(result.phase == BOARD_TEST_START && result.start_rc == BOARD_CONTROL_ERR_EKF);
        assert(r->stage == (f == START_MISS ? BOARD_CONTROL_CHECK_START : BOARD_CONTROL_CHECK_PREFLIGHT));
        assert(r->pos_fresh_mask == 0x0B && !r->wheel_ok && !r->lost_ms);
    } else if (result.failed) {
        assert(result.phase == BOARD_TEST_RUN && result.start_rc == 0);
        assert(r->stage == BOARD_CONTROL_CHECK_RUN);
    }
    if (f == READ_FAIL) assert(!r->read_ok && !r->updates);
    if (f == INVALID) assert(r->read_ok && !r->valid);
    if (f == LONG_GAP) {
        assert(r->age_ms == 3 && r->missed == 26 && r->pos_fresh_mask == 0x0D);
        assert(r->lost_ms == 500 && rows[n - 2].lost_ms == 480 && !rows[n - 2].rejected);
        assert(r->tick_ms < rows[n - 26].tick_ms);
    }
    if (f == SHORT_GAP) {
        assert(rows[n - 17].lost_ms == 480 && rows[n - 16].lost_ms == 0);
        assert(r->wheel_ok && r->missed == 25 && !r->lost_ms);
    }
    Board_Control_Stop();
    Board_Control_Trace_t last;
    assert(Board_Control_GetTrace(&last, 1) == 1 && !memcmp(&last, r, sizeof(last)));
}

int main(void)
{
    Board_Control_Init();
    for (int i = CLEAN; i <= INVALID; ++i) run((enum Fault)i);
    printf("control: PASS\n");
    return 0;
}
