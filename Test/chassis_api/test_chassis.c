// Host contract test for Board_Chassis facade. The lower localization/control
// modules are mocked so the facade mappings and argument conversions can be
// checked without HAL/FreeRTOS.
#include "Board_Chassis.h"
#include "Board_Control.h"
#include "Board_Localization.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static int loc_init_count;
static int ctrl_init_count;
static uint8_t loc_enabled;
static int loc_get_ok;
static Board_Localization_Snapshot_t loc_snap;
static int loc_reset_count;

static int ctrl_get_ok;
static int ctrl_active;
static Board_Control_Status_t ctrl_status;

static int start_move_ret;
static int start_move_calls;
static float start_move_dx;
static float start_move_dy;
static uint32_t start_move_timeout;

static int start_vel_ret;
static int start_vel_calls;

static int start_yaw_target_ret;
static int start_yaw_target_calls;
static float start_yaw_target;
static uint32_t start_yaw_target_timeout;

static int hold_ret;
static int hold_calls;
static uint32_t hold_timeout;

static int update_target_ret;
static int update_target_calls;
static float update_target_x;
static float update_target_y;
static uint32_t update_target_timeout;

static int update_vel_ret;
static int update_vel_calls;
static float update_vel_x;
static float update_vel_y;

static int stop_calls;

static void reset_mocks(void)
{
    loc_init_count = 0;
    ctrl_init_count = 0;
    loc_enabled = 0U;
    loc_get_ok = 1;
    memset(&loc_snap, 0, sizeof(loc_snap));
    loc_snap.valid = 1U;
    loc_snap.wheel_ok = 1U;
    loc_reset_count = 0;

    ctrl_get_ok = 1;
    ctrl_active = 0;
    memset(&ctrl_status, 0, sizeof(ctrl_status));
    ctrl_status.mode = BOARD_CONTROL_MODE_IDLE;
    ctrl_status.reason = BOARD_CONTROL_REASON_NONE;

    start_move_ret = BOARD_CONTROL_OK;
    start_move_calls = 0;
    start_move_dx = 0.0f;
    start_move_dy = 0.0f;
    start_move_timeout = 0U;

    start_vel_ret = BOARD_CONTROL_OK;
    start_vel_calls = 0;

    start_yaw_target_ret = BOARD_CONTROL_OK;
    start_yaw_target_calls = 0;
    start_yaw_target = 0.0f;
    start_yaw_target_timeout = 0U;

    hold_ret = BOARD_CONTROL_OK;
    hold_calls = 0;
    hold_timeout = 0U;

    update_target_ret = BOARD_CONTROL_OK;
    update_target_calls = 0;
    update_target_x = 0.0f;
    update_target_y = 0.0f;
    update_target_timeout = 0U;

    update_vel_ret = BOARD_CONTROL_OK;
    update_vel_calls = 0;
    update_vel_x = 0.0f;
    update_vel_y = 0.0f;

    stop_calls = 0;
}

void Board_Localization_Init(void) { loc_init_count++; }
void Board_Localization_RequestReset(void) { loc_reset_count++; }
void Board_Localization_SetEnabled(uint8_t enable) { loc_enabled = (enable != 0U) ? 1U : 0U; }
uint8_t Board_Localization_IsEnabled(void) { return loc_enabled; }
uint8_t Board_Localization_GetSnapshot(Board_Localization_Snapshot_t *out)
{
    if ((loc_get_ok == 0) || (out == NULL))
    {
        return 0U;
    }
    *out = loc_snap;
    return 1U;
}

void Board_Control_Init(void) { ctrl_init_count++; }
int Board_Control_StartMove(float dx_m, float dy_m, uint32_t timeout_ms)
{
    start_move_calls++;
    start_move_dx = dx_m;
    start_move_dy = dy_m;
    start_move_timeout = timeout_ms;
    return start_move_ret;
}
int Board_Control_StartVelocity(float vx_mps, float vy_mps, uint32_t timeout_ms)
{
    (void)vx_mps;
    (void)vy_mps;
    (void)timeout_ms;
    start_vel_calls++;
    return start_vel_ret;
}
int Board_Control_StartYawTarget(float yaw_ref, uint32_t timeout_ms)
{
    start_yaw_target_calls++;
    start_yaw_target = yaw_ref;
    start_yaw_target_timeout = timeout_ms;
    return start_yaw_target_ret;
}
int Board_Control_Hold(uint32_t timeout_ms)
{
    hold_calls++;
    hold_timeout = timeout_ms;
    return hold_ret;
}
int Board_Control_UpdateTarget(float x_ref, float y_ref, uint32_t timeout_ms)
{
    update_target_calls++;
    update_target_x = x_ref;
    update_target_y = y_ref;
    update_target_timeout = timeout_ms;
    return update_target_ret;
}
int Board_Control_UpdateVelocity(float vx_mps, float vy_mps)
{
    update_vel_calls++;
    update_vel_x = vx_mps;
    update_vel_y = vy_mps;
    return update_vel_ret;
}
void Board_Control_Stop(void)
{
    stop_calls++;
    ctrl_active = 0;
    ctrl_status.active = 0U;
    ctrl_status.mode = BOARD_CONTROL_MODE_IDLE;
    ctrl_status.reason = BOARD_CONTROL_REASON_USER;
}
uint8_t Board_Control_IsActive(void) { return (ctrl_active != 0) ? 1U : 0U; }
uint8_t Board_Control_GetStatus(Board_Control_Status_t *out)
{
    if ((ctrl_get_ok == 0) || (out == NULL))
    {
        return 0U;
    }
    *out = ctrl_status;
    return 1U;
}

static void test_before_init_and_init(void)
{
    reset_mocks();
    assert(Board_Chassis_IsReady() == 0U);
    assert(Board_Chassis_IsBusy() == 0U);
    assert(Board_Chassis_Move(0.1f, 0.0f, 5000U) == (int)BOARD_CHASSIS_ERR_NOT_READY);
    assert(Board_Chassis_EnableLocalization() == (int)BOARD_CHASSIS_ERR_NOT_READY);

    Board_Chassis_Init();
    assert(loc_init_count == 1);
    assert(ctrl_init_count == 1);
    Board_Chassis_Init();
    assert(loc_init_count == 1);
    assert(ctrl_init_count == 1);
}

static void test_lifecycle(void)
{
    reset_mocks();
    loc_enabled = 1U;
    Board_Chassis_Init();
    Board_Chassis_Init();
    assert(loc_enabled == 1U);

    loc_enabled = 0U;
    assert(Board_Chassis_EnableLocalization() == (int)BOARD_CHASSIS_OK);
    assert(loc_enabled == 1U);
    assert(Board_Chassis_DisableLocalization() == (int)BOARD_CHASSIS_OK);
    assert(loc_enabled == 0U);
    assert(stop_calls == 1);
    assert(Board_Chassis_ResetPose() == (int)BOARD_CHASSIS_OK);
    assert(loc_reset_count == 1);
    assert(stop_calls == 2);
}

static void test_pose_and_ready(void)
{
    reset_mocks();
    loc_snap.x = 1.25f;
    loc_snap.y = -0.5f;
    loc_snap.yaw = 0.75f;
    loc_snap.vx = 0.12f;
    loc_snap.vy = -0.03f;
    loc_snap.omega = 0.25f;
    loc_snap.valid = 1U;
    loc_snap.wheel_ok = 1U;
    loc_enabled = 1U;

    {
        Board_Chassis_Pose_t pose;

        assert(Board_Chassis_GetPose(&pose) == 1U);
        assert(pose.x == loc_snap.x && pose.y == loc_snap.y && pose.yaw == loc_snap.yaw);
        assert(pose.vx == loc_snap.vx && pose.vy == loc_snap.vy && pose.omega == loc_snap.omega);
        assert(pose.valid == 1U && pose.enabled == 1U && pose.ready == 1U);
        assert(Board_Chassis_IsReady() == 1U);
    }
    loc_snap.wheel_ok = 0U;
    assert(Board_Chassis_IsReady() == 0U);
    loc_snap.wheel_ok = 1U;
    loc_snap.valid = 0U;
    assert(Board_Chassis_IsReady() == 0U);
    loc_snap.valid = 1U;
    loc_get_ok = 0;
    assert(Board_Chassis_IsReady() == 0U);
    {
        Board_Chassis_Pose_t pose;
        assert(Board_Chassis_GetPose(&pose) == 0U);
    }
    loc_get_ok = 1;
    assert(Board_Chassis_GetPose(NULL) == 0U);
}

static void test_motion_commands(void)
{
    reset_mocks();
    loc_enabled = 1U;
    Board_Chassis_Init();
    Board_Chassis_Init();

    assert(Board_Chassis_Move(0.2f, -0.3f, 5000U) == (int)BOARD_CHASSIS_OK);
    assert(start_move_calls == 1);
    assert(start_move_dx == 0.2f && start_move_dy == -0.3f);
    assert(start_move_timeout == 5000U);

    start_move_ret = BOARD_CONTROL_ERR_EKF;
    assert(Board_Chassis_Move(0.1f, 0.0f, 5000U) == (int)BOARD_CHASSIS_ERR_LOCALIZATION);
    start_move_ret = BOARD_CONTROL_ERR_BUS;
    assert(Board_Chassis_Move(0.1f, 0.0f, 5000U) == (int)BOARD_CHASSIS_ERR_BUS);
    start_move_ret = BOARD_CONTROL_ERR_NOT_READY;
    assert(Board_Chassis_Move(0.1f, 0.0f, 5000U) == (int)BOARD_CHASSIS_ERR_NOT_READY);
    start_move_ret = BOARD_CONTROL_ERR_ARG;
    assert(Board_Chassis_Move(0.1f, 0.0f, 5000U) == (int)BOARD_CHASSIS_ERR_ARG);
    start_move_ret = -99;
    assert(Board_Chassis_Move(0.1f, 0.0f, 5000U) == (int)BOARD_CHASSIS_ERR_FAULT);
    start_move_ret = BOARD_CONTROL_OK;

    // World target (2,3) from pose (1,2) at +90 deg yaw => body (fwd 1, left -1).
    loc_snap.x = 1.0f;
    loc_snap.y = 2.0f;
    loc_snap.yaw = 1.57079633f;
    loc_snap.valid = 1U;
    start_move_calls = 0;
    assert(Board_Chassis_MoveTo(2.0f, 3.0f, 7000U) == (int)BOARD_CHASSIS_OK);
    assert(start_move_calls == 1);
    assert(fabsf(start_move_dx - 1.0f) < 1e-5f);
    assert(fabsf(start_move_dy + 1.0f) < 1e-5f);
    assert(start_move_timeout == 7000U);

    start_move_calls = 0;
    assert(Board_Chassis_MoveTo(NAN, 0.0f, 1000U) == (int)BOARD_CHASSIS_ERR_ARG);
    assert(start_move_calls == 0);
    loc_snap.valid = 0U;
    assert(Board_Chassis_MoveTo(2.0f, 3.0f, 1000U) == (int)BOARD_CHASSIS_ERR_LOCALIZATION);
    loc_snap.valid = 1U;

    // TurnTo wraps 4 rad -> 4 - 2*pi.
    assert(Board_Chassis_TurnTo(4.0f, 6000U) == (int)BOARD_CHASSIS_OK);
    assert(start_yaw_target_calls == 1);
    assert(fabsf(start_yaw_target - (4.0f - 6.28318531f)) < 1e-5f);
    assert(start_yaw_target_timeout == 6000U);

    // TurnBy from 3 rad + 0.5 rad -> wraps to -(2*pi - 3.5).
    loc_snap.yaw = 3.0f;
    start_yaw_target_calls = 0;
    assert(Board_Chassis_TurnBy(0.5f, 6000U) == (int)BOARD_CHASSIS_OK);
    assert(start_yaw_target_calls == 1);
    assert(fabsf(start_yaw_target - (3.5f - 6.28318531f)) < 1e-5f);
    assert(Board_Chassis_TurnTo(NAN, 1000U) == (int)BOARD_CHASSIS_ERR_ARG);
    assert(Board_Chassis_TurnBy(INFINITY, 1000U) == (int)BOARD_CHASSIS_ERR_ARG);

    assert(Board_Chassis_Hold(0U) == (int)BOARD_CHASSIS_OK);
    assert(hold_calls == 1 && hold_timeout == 0U);
    assert(Board_Chassis_SetVelocity(0.2f, -0.1f, 3000U) == (int)BOARD_CHASSIS_OK);
    assert(start_vel_calls == 1);
    assert(Board_Chassis_UpdateTarget(1.5f, -2.5f, 4000U) == (int)BOARD_CHASSIS_OK);
    assert(update_target_calls == 1);
    assert(update_target_x == 1.5f && update_target_y == -2.5f);
    assert(update_target_timeout == 4000U);
    assert(Board_Chassis_UpdateVelocity(0.3f, 0.1f) == (int)BOARD_CHASSIS_OK);
    assert(update_vel_calls == 1);
    assert(update_vel_x == 0.3f && update_vel_y == 0.1f);

    assert(Board_Chassis_Stop() == (int)BOARD_CHASSIS_OK);
    assert(stop_calls == 1);
}

static void test_status_mapping(void)
{
    reset_mocks();
    loc_enabled = 1U;
    Board_Chassis_Init();
    Board_Chassis_Init();

    loc_snap.x = 0.4f;
    loc_snap.y = -0.2f;
    loc_snap.yaw = 0.1f;
    loc_snap.vx = 0.05f;
    loc_snap.vy = -0.02f;
    loc_snap.omega = 0.3f;
    loc_snap.valid = 1U;
    loc_snap.wheel_ok = 1U;

    {
        Board_Chassis_Status_t st;

        ctrl_active = 1;
        ctrl_status.active = 1U;
        ctrl_status.mode = BOARD_CONTROL_MODE_VELOCITY;
        ctrl_status.reason = BOARD_CONTROL_REASON_NONE;
        ctrl_status.timeout_ms = 1000U;
        ctrl_status.elapsed_ms = 123U;
        ctrl_status.x_ref = 1.0f;
        ctrl_status.y_ref = 2.0f;
        ctrl_status.yaw_ref = 3.0f;
        ctrl_status.ex = 0.01f;
        ctrl_status.ey = 0.02f;
        ctrl_status.eyaw = 0.03f;
        ctrl_status.vx_cmd = 0.2f;
        ctrl_status.vy_cmd = 0.3f;
        ctrl_status.omega_cmd = 0.4f;

        assert(Board_Chassis_GetStatus(&st) == 1U);
        assert(st.state == BOARD_CHASSIS_STATE_RUNNING);
        assert(st.mode == BOARD_CHASSIS_MODE_VELOCITY);
        assert(st.reason == BOARD_CHASSIS_REASON_NONE);
        assert(st.active == 1U && st.ready == 1U);
        assert(st.localization_enabled == 1U && st.localization_valid == 1U);
        assert(st.timeout_ms == 1000U && st.elapsed_ms == 123U);
        assert(st.x_ref == 1.0f && st.y_ref == 2.0f && st.yaw_ref == 3.0f);
        assert(st.x == loc_snap.x && st.y == loc_snap.y && st.yaw == loc_snap.yaw);
        assert(st.vx == loc_snap.vx && st.vy == loc_snap.vy && st.omega == loc_snap.omega);
        assert(st.ex == 0.01f && st.ey == 0.02f && st.eyaw == 0.03f);
        assert(st.vx_cmd == 0.2f && st.vy_cmd == 0.3f && st.omega_cmd == 0.4f);
        assert(Board_Chassis_IsBusy() == 1U);
    }

    {
        static const struct
        {
            uint8_t active;
            uint8_t lower_reason;
            Board_Chassis_State_t state;
            Board_Chassis_Reason_t reason;
        } cases[] = {
            {0U, BOARD_CONTROL_REASON_NONE, BOARD_CHASSIS_STATE_IDLE, BOARD_CHASSIS_REASON_NONE},
            {0U, BOARD_CONTROL_REASON_TARGET, BOARD_CHASSIS_STATE_DONE, BOARD_CHASSIS_REASON_TARGET},
            {0U, BOARD_CONTROL_REASON_USER, BOARD_CHASSIS_STATE_STOPPED, BOARD_CHASSIS_REASON_STOPPED},
            {0U, BOARD_CONTROL_REASON_TIMEOUT, BOARD_CHASSIS_STATE_FAILED, BOARD_CHASSIS_REASON_TIMEOUT},
            {0U, BOARD_CONTROL_REASON_EKF, BOARD_CHASSIS_STATE_FAILED, BOARD_CHASSIS_REASON_LOCALIZATION},
            {0U, BOARD_CONTROL_REASON_BUS, BOARD_CHASSIS_STATE_FAILED, BOARD_CHASSIS_REASON_BUS},
            {0U, BOARD_CONTROL_REASON_LQR, BOARD_CHASSIS_STATE_FAILED, BOARD_CHASSIS_REASON_CONTROL},
            {0U, BOARD_CONTROL_REASON_YAW, BOARD_CHASSIS_STATE_FAILED, BOARD_CHASSIS_REASON_YAW},
        };
        size_t i;

        for (i = 0U; i < (sizeof(cases) / sizeof(cases[0])); i++)
        {
            Board_Chassis_Status_t st;

            ctrl_active = (cases[i].active != 0U) ? 1 : 0;
            ctrl_status.active = cases[i].active;
            ctrl_status.reason = cases[i].lower_reason;
            assert(Board_Chassis_GetStatus(&st) == 1U);
            assert(st.state == cases[i].state);
            assert(st.reason == cases[i].reason);
        }
    }

    ctrl_get_ok = 0;
    {
        Board_Chassis_Status_t st;
        assert(Board_Chassis_GetStatus(&st) == 0U);
    }
    ctrl_get_ok = 1;
    assert(Board_Chassis_GetStatus(NULL) == 0U);

    ctrl_status.active = 0U;
    ctrl_status.mode = BOARD_CONTROL_MODE_IDLE;
    ctrl_status.reason = BOARD_CONTROL_REASON_NONE;
    loc_get_ok = 0;
    {
        Board_Chassis_Status_t st;
        assert(Board_Chassis_GetStatus(&st) == 1U);
        assert(st.localization_valid == 0U && st.ready == 0U);
    }
    loc_get_ok = 1;
}

int main(void)
{
    test_before_init_and_init();
    test_pose_and_ready();
    test_lifecycle();
    test_motion_commands();
    test_status_mapping();
    printf("chassis api: PASS\n");
    return 0;
}
