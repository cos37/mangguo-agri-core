// Host execution check for Board_ControlTest shape paths.
// Uses the real path generator/runner with a perfect mock controller:
// each StartMove moves the simulated pose exactly to the requested body delta target.
#include "Board_ControlTest.h"
#include "Board_Control.h"
#include "Board_Localization.h"
#include "Board_Motor.h"
#include "FreeRTOS.h"
#include "task.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static HostTask task_fn;
static uint32_t now;
static float loc_x;
static float loc_y;
static float loc_yaw;
static float target_x[BOARD_SHAPE_MAX_POINTS];
static float target_y[BOARD_SHAPE_MAX_POINTS];
static uint32_t target_count;
static uint8_t control_active;
static uint8_t control_mode;   // 0=idle, 1=position, 2=velocity
static float vel_x;
static float vel_y;
static uint32_t target_ms;

uint32_t HAL_GetTick(void) { return now; }

BaseType_t host_create(HostTask fn, const char *name, TaskHandle_t *handle)
{
    (void)name;
    task_fn = fn;
    *handle = (void *)1;
    return pdPASS;
}

void vTaskDelay(uint32_t ms)
{
    // 速度模式：完美执行速度指令；位置模式：由 StartMove/UpdateTarget 直接到点。
    if ((control_active != 0U) && (control_mode == 2U))
    {
        float dt = (float)ms / 1000.0f;
        float c = cosf(loc_yaw);
        float s = sinf(loc_yaw);

        loc_x += (c * vel_x - s * vel_y) * dt;
        loc_y += (s * vel_x + c * vel_y) * dt;
    }
    now += ms;
    // 完美位置控制器：到达目标 300ms 后自动 TARGET 停止；速度模式不自动停。
    if ((control_active != 0U) && (control_mode == 1U) &&
        ((now - target_ms) >= 300U))
    {
        control_active = 0U;
    }
}
void vTaskDelete(TaskHandle_t handle)
{
    // 真实固件里这是任务最后一句、不返回；host 让任务函数自然返回即可，
    // 避免 Windows setjmp/longjmp 跨 SEH 帧偶发崩溃。
    (void)handle;
}

uint8_t Board_Localization_IsEnabled(void) { return 1U; }
uint8_t Board_Localization_GetSnapshot(Board_Localization_Snapshot_t *out)
{
    memset(out, 0, sizeof(*out));
    out->x = loc_x;
    out->y = loc_y;
    out->yaw = loc_yaw;
    out->valid = 1U;
    out->enabled = 1U;
    out->wheel_ok = 1U;
    out->pos_fresh_mask = 0x0FU;
    out->last_update_ms = now;
    out->updates = now;
    return 1U;
}

int Board_Control_StartMove(float dx_m, float dy_m, uint32_t timeout_ms)
{
    float c = cosf(loc_yaw);
    float s = sinf(loc_yaw);

    (void)timeout_ms;
    assert(target_count < BOARD_SHAPE_MAX_POINTS);
    loc_x += c * dx_m - s * dy_m;
    loc_y += s * dx_m + c * dy_m;
    target_x[target_count] = loc_x;
    target_y[target_count] = loc_y;
    target_count++;
    control_active = 1U;
    control_mode = 1U;
    target_ms = now;
    return BOARD_CONTROL_OK;
}

int Board_Control_StartVelocity(float vx_mps, float vy_mps, uint32_t timeout_ms)
{
    (void)timeout_ms;
    vel_x = vx_mps;
    vel_y = vy_mps;
    control_active = 1U;
    control_mode = 2U;
    target_ms = now;
    return BOARD_CONTROL_OK;
}

int Board_Control_UpdateVelocity(float vx_mps, float vy_mps)
{
    if ((control_active == 0U) || (control_mode != 2U))
    {
        return BOARD_CONTROL_ERR_NOT_READY;
    }
    vel_x = vx_mps;
    vel_y = vy_mps;
    return BOARD_CONTROL_OK;
}

int Board_Control_UpdateTarget(float x_ref, float y_ref, uint32_t timeout_ms)
{
    (void)timeout_ms;
    if (control_active == 0U)
    {
        return BOARD_CONTROL_ERR_NOT_READY;
    }
    assert(target_count < BOARD_SHAPE_MAX_POINTS);
    loc_x = x_ref;
    loc_y = y_ref;
    target_x[target_count] = loc_x;
    target_y[target_count] = loc_y;
    target_count++;
    target_ms = now;
    return BOARD_CONTROL_OK;
}

void Board_Control_Stop(void)
{
    control_active = 0U;
    control_mode = 0U;
}
void Board_Control_StopWithReason(Board_Control_Reason_t reason)
{
    (void)reason;
    control_active = 0U;
    control_mode = 0U;
}
uint8_t Board_Control_IsActive(void) { return control_active; }
uint8_t Board_Control_GetStatus(Board_Control_Status_t *out)
{
    memset(out, 0, sizeof(*out));
    out->active = control_active;
    out->reason = (control_active != 0U) ? BOARD_CONTROL_REASON_NONE
                                         : BOARD_CONTROL_REASON_TARGET;
    return 1U;
}

emm42_motor_t *Board_Motor_GetPosition(Board_Motor_Pos_t pos)
{
    (void)pos;
    return NULL;
}
int emm42_motor_query_voltage(emm42_motor_t *m) { (void)m; return 0; }
void emm42_motor_get_snapshot(const emm42_motor_t *m,
                              emm42_motor_snapshot_t *s)
{
    (void)m;
    (void)s;
}

static void run_shape(Board_Shape_t shape, float size_a, float size_b)
{
    Board_ControlTest_Result_t result;
    float expect_x[BOARD_SHAPE_MAX_POINTS];
    float expect_y[BOARD_SHAPE_MAX_POINTS];
    float c;
    float s;
    uint8_t expect_points;
    uint8_t i;

    target_count = 0U;
    control_active = 0U;
    control_mode = 0U;
    vel_x = 0.0f;
    vel_y = 0.0f;
    loc_x = 0.0f;
    loc_y = 0.0f;
    loc_yaw = 0.3f;
    now = 1000U;

    assert(Board_ControlTest_StartShape(shape, size_a, size_b, 30000U) == 0);
    assert(Board_ControlTest_IsActive() == 1U);
    // A second start while running must be rejected before touching the point arrays.
    assert(Board_ControlTest_StartShape(BOARD_SHAPE_HEART, 0.8f, 0.0f, 30000U) == -1);

    task_fn(NULL);

    assert(Board_ControlTest_IsActive() == 0U);
    assert(Board_ControlTest_GetResult(&result) == 1U);
    assert(result.done && !result.failed);
    assert(result.shape == (uint8_t)shape);
    assert(result.legs_done == result.legs_total);
    assert(result.legs_total == (uint8_t)(target_count));
    assert(fabsf(result.closure_m) < 1e-4f);
    assert(fabsf(loc_x) < 1e-4f && fabsf(loc_y) < 1e-4f);

    expect_points = Board_Shape_Build(shape, size_a, size_b, expect_x, expect_y,
                                      (uint8_t)BOARD_SHAPE_MAX_POINTS);
    assert(expect_points == (uint8_t)(target_count + 1U));
    c = cosf(0.3f);
    s = sinf(0.3f);
    for (i = 0U; i < target_count; i++)
    {
        float wx = c * expect_x[i + 1U] - s * expect_y[i + 1U];
        float wy = s * expect_x[i + 1U] + c * expect_y[i + 1U];

        assert(fabsf(target_x[i] - wx) < 1e-4f);
        assert(fabsf(target_y[i] - wy) < 1e-4f);
    }
    printf("shape run %u (%u legs): PASS\n", (unsigned)shape,
           (unsigned)result.legs_total);
}

static void run_heart_velocity(void)
{
    Board_ControlTest_Result_t result;

    target_count = 0U;
    control_active = 0U;
    control_mode = 0U;
    vel_x = 0.0f;
    vel_y = 0.0f;
    loc_x = 0.0f;
    loc_y = 0.0f;
    loc_yaw = 0.3f;
    now = 1000U;

    assert(Board_ControlTest_StartHeartVelocity(0.8f, 0.4f) == 0);
    assert(Board_ControlTest_IsActive() == 1U);
    task_fn(NULL);

    assert(Board_ControlTest_IsActive() == 0U);
    assert(Board_ControlTest_GetResult(&result) == 1U);
    assert(result.done && !result.failed);
    assert(result.shape == (uint8_t)BOARD_SHAPE_HEART_VEL);
    assert(result.legs_total == 1U && result.legs_done == 1U);
    assert(result.speed_mm_s == 400U);
    assert(result.closure_m < 0.05f);
    assert(result.max_leg_err_m < 0.05f);
    assert(fabsf(loc_x) < 0.05f && fabsf(loc_y) < 0.05f);
    printf("heart_vel: PASS closure=%.1fmm maxerr=%.1fmm\n",
           (double)(result.closure_m * 1000.0f),
           (double)(result.max_leg_err_m * 1000.0f));
}

int main(void)
{
    run_shape(BOARD_SHAPE_RECT, 1.0f, 0.6f);
    run_shape(BOARD_SHAPE_STAR, 0.8f, 0.0f);
    run_shape(BOARD_SHAPE_HEART, 0.8f, 0.0f);
    run_heart_velocity();
    printf("shape run: PASS\n");
    return 0;
}
