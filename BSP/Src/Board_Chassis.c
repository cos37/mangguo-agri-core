#include "Board_Chassis.h"
#include "Board_Control.h"
#include "Board_Localization.h"
#include <math.h>
#include <stddef.h>
#include <string.h>

#define CHASSIS_PI 3.14159265358979323846f
#define CHASSIS_TWO_PI (2.0f * CHASSIS_PI)

static uint8_t s_initialized;

static float Chassis_WrapAngle(float angle)
{
    while (angle > CHASSIS_PI)
    {
        angle -= CHASSIS_TWO_PI;
    }
    while (angle < -CHASSIS_PI)
    {
        angle += CHASSIS_TWO_PI;
    }
    return angle;
}

static Board_Chassis_Result_t Chassis_MapResult(int rc)
{
    switch (rc)
    {
        case BOARD_CONTROL_OK:
            return BOARD_CHASSIS_OK;
        case BOARD_CONTROL_ERR_ARG:
            return BOARD_CHASSIS_ERR_ARG;
        case BOARD_CONTROL_ERR_EKF:
            return BOARD_CHASSIS_ERR_LOCALIZATION;
        case BOARD_CONTROL_ERR_BUS:
            return BOARD_CHASSIS_ERR_BUS;
        case BOARD_CONTROL_ERR_NOT_READY:
            return BOARD_CHASSIS_ERR_NOT_READY;
        default:
            return BOARD_CHASSIS_ERR_FAULT;
    }
}

static Board_Chassis_Mode_t Chassis_MapMode(uint8_t mode)
{
    if (mode == (uint8_t)BOARD_CONTROL_MODE_POSITION)
    {
        return BOARD_CHASSIS_MODE_POSITION;
    }
    if (mode == (uint8_t)BOARD_CONTROL_MODE_VELOCITY)
    {
        return BOARD_CHASSIS_MODE_VELOCITY;
    }
    return BOARD_CHASSIS_MODE_IDLE;
}

static Board_Chassis_Reason_t Chassis_MapReason(uint8_t reason)
{
    switch (reason)
    {
        case BOARD_CONTROL_REASON_TARGET:
            return BOARD_CHASSIS_REASON_TARGET;
        case BOARD_CONTROL_REASON_USER:
            return BOARD_CHASSIS_REASON_STOPPED;
        case BOARD_CONTROL_REASON_TIMEOUT:
            return BOARD_CHASSIS_REASON_TIMEOUT;
        case BOARD_CONTROL_REASON_EKF:
            return BOARD_CHASSIS_REASON_LOCALIZATION;
        case BOARD_CONTROL_REASON_BUS:
            return BOARD_CHASSIS_REASON_BUS;
        case BOARD_CONTROL_REASON_LQR:
            return BOARD_CHASSIS_REASON_CONTROL;
        case BOARD_CONTROL_REASON_YAW:
            return BOARD_CHASSIS_REASON_YAW;
        case BOARD_CONTROL_REASON_NONE:
            return BOARD_CHASSIS_REASON_NONE;
        default:
            return BOARD_CHASSIS_REASON_CONTROL;
    }
}

static Board_Chassis_State_t Chassis_MapState(uint8_t active, uint8_t reason)
{
    if (active != 0U)
    {
        return BOARD_CHASSIS_STATE_RUNNING;
    }
    if (reason == (uint8_t)BOARD_CONTROL_REASON_TARGET)
    {
        return BOARD_CHASSIS_STATE_DONE;
    }
    if (reason == (uint8_t)BOARD_CONTROL_REASON_USER)
    {
        return BOARD_CHASSIS_STATE_STOPPED;
    }
    if (reason == (uint8_t)BOARD_CONTROL_REASON_NONE)
    {
        return BOARD_CHASSIS_STATE_IDLE;
    }
    return BOARD_CHASSIS_STATE_FAILED;
}

static uint8_t Chassis_ReadyFromSnapshot(const Board_Localization_Snapshot_t *loc,
                                         uint8_t enabled)
{
    return ((enabled != 0U) && (loc->valid != 0U) && (loc->wheel_ok != 0U)) ? 1U : 0U;
}

void Board_Chassis_Init(void)
{
    if (s_initialized != 0U)
    {
        return;
    }
    Board_Localization_Init();
    Board_Control_Init();
    s_initialized = 1U;
}

int Board_Chassis_EnableLocalization(void)
{
    if (s_initialized == 0U)
    {
        return (int)BOARD_CHASSIS_ERR_NOT_READY;
    }
    Board_Localization_SetEnabled(1U);
    return (int)BOARD_CHASSIS_OK;
}

int Board_Chassis_DisableLocalization(void)
{
    if (s_initialized == 0U)
    {
        return (int)BOARD_CHASSIS_ERR_NOT_READY;
    }
    // 先停控制再关 EKF，避免运动任务在下一拍因定位失效而突然保护停车。
    Board_Control_Stop();
    Board_Localization_SetEnabled(0U);
    return (int)BOARD_CHASSIS_OK;
}

int Board_Chassis_ResetPose(void)
{
    if (s_initialized == 0U)
    {
        return (int)BOARD_CHASSIS_ERR_NOT_READY;
    }
    // 运动中原点变化会让剩余目标失去意义；先停车，再由 EKF 任务在下拍归零。
    Board_Control_Stop();
    Board_Localization_RequestReset();
    return (int)BOARD_CHASSIS_OK;
}

uint8_t Board_Chassis_IsReady(void)
{
    Board_Localization_Snapshot_t loc;
    uint8_t enabled;

    if (s_initialized == 0U)
    {
        return 0U;
    }
    enabled = Board_Localization_IsEnabled();
    if ((enabled == 0U) || (Board_Localization_GetSnapshot(&loc) == 0U))
    {
        return 0U;
    }
    return Chassis_ReadyFromSnapshot(&loc, enabled);
}

uint8_t Board_Chassis_GetPose(Board_Chassis_Pose_t *out)
{
    Board_Localization_Snapshot_t loc;
    uint8_t enabled;

    if ((s_initialized == 0U) || (out == NULL) ||
        (Board_Localization_GetSnapshot(&loc) == 0U))
    {
        return 0U;
    }
    enabled = Board_Localization_IsEnabled();
    memset(out, 0, sizeof(*out));
    out->x = loc.x;
    out->y = loc.y;
    out->yaw = loc.yaw;
    out->vx = loc.vx;
    out->vy = loc.vy;
    out->omega = loc.omega;
    out->valid = loc.valid;
    out->enabled = enabled;
    out->ready = Chassis_ReadyFromSnapshot(&loc, enabled);
    return 1U;
}

uint8_t Board_Chassis_GetStatus(Board_Chassis_Status_t *out)
{
    Board_Control_Status_t st;
    Board_Localization_Snapshot_t loc;
    uint8_t enabled;
    uint8_t loc_ok;

    if ((s_initialized == 0U) || (out == NULL) ||
        (Board_Control_GetStatus(&st) == 0U))
    {
        return 0U;
    }
    memset(out, 0, sizeof(*out));
    enabled = Board_Localization_IsEnabled();
    loc_ok = Board_Localization_GetSnapshot(&loc);
    out->state = Chassis_MapState(st.active, st.reason);
    out->mode = Chassis_MapMode(st.mode);
    out->reason = Chassis_MapReason(st.reason);
    out->active = st.active;
    out->localization_enabled = enabled;
    if (loc_ok != 0U)
    {
        out->localization_valid = loc.valid;
        out->ready = Chassis_ReadyFromSnapshot(&loc, enabled);
        out->x = loc.x;
        out->y = loc.y;
        out->yaw = loc.yaw;
        out->vx = loc.vx;
        out->vy = loc.vy;
        out->omega = loc.omega;
    }
    out->timeout_ms = st.timeout_ms;
    out->elapsed_ms = st.elapsed_ms;
    out->x_ref = st.x_ref;
    out->y_ref = st.y_ref;
    out->yaw_ref = st.yaw_ref;
    out->ex = st.ex;
    out->ey = st.ey;
    out->eyaw = st.eyaw;
    out->vx_cmd = st.vx_cmd;
    out->vy_cmd = st.vy_cmd;
    out->omega_cmd = st.omega_cmd;
    return 1U;
}

uint8_t Board_Chassis_IsBusy(void)
{
    if (s_initialized == 0U)
    {
        return 0U;
    }
    return Board_Control_IsActive();
}

int Board_Chassis_Move(float dx_m, float dy_m, uint32_t timeout_ms)
{
    if (s_initialized == 0U)
    {
        return (int)BOARD_CHASSIS_ERR_NOT_READY;
    }
    return (int)Chassis_MapResult(Board_Control_StartMove(dx_m, dy_m, timeout_ms));
}

int Board_Chassis_MoveTo(float x_m, float y_m, uint32_t timeout_ms)
{
    Board_Localization_Snapshot_t loc;
    uint8_t enabled;
    float dx_world;
    float dy_world;
    float c;
    float s;
    float dx_body;
    float dy_body;

    if (s_initialized == 0U)
    {
        return (int)BOARD_CHASSIS_ERR_NOT_READY;
    }
    if ((!isfinite(x_m)) || (!isfinite(y_m)))
    {
        return (int)BOARD_CHASSIS_ERR_ARG;
    }
    enabled = Board_Localization_IsEnabled();
    if ((enabled == 0U) || (Board_Localization_GetSnapshot(&loc) == 0U) ||
        (loc.valid == 0U))
    {
        return (int)BOARD_CHASSIS_ERR_LOCALIZATION;
    }
    // 世界系目标按当前位姿换成车体系增量；控制环内部仍保持当前 yaw。
    dx_world = x_m - loc.x;
    dy_world = y_m - loc.y;
    c = cosf(loc.yaw);
    s = sinf(loc.yaw);
    dx_body = c * dx_world + s * dy_world;
    dy_body = -s * dx_world + c * dy_world;
    return (int)Chassis_MapResult(Board_Control_StartMove(dx_body, dy_body, timeout_ms));
}

int Board_Chassis_TurnTo(float yaw_rad, uint32_t timeout_ms)
{
    if (s_initialized == 0U)
    {
        return (int)BOARD_CHASSIS_ERR_NOT_READY;
    }
    if (!isfinite(yaw_rad))
    {
        return (int)BOARD_CHASSIS_ERR_ARG;
    }
    return (int)Chassis_MapResult(Board_Control_StartYawTarget(
        Chassis_WrapAngle(yaw_rad), timeout_ms));
}

int Board_Chassis_TurnBy(float delta_yaw_rad, uint32_t timeout_ms)
{
    Board_Localization_Snapshot_t loc;
    float target_yaw;

    if (s_initialized == 0U)
    {
        return (int)BOARD_CHASSIS_ERR_NOT_READY;
    }
    if (!isfinite(delta_yaw_rad))
    {
        return (int)BOARD_CHASSIS_ERR_ARG;
    }
    if ((Board_Localization_IsEnabled() == 0U) ||
        (Board_Localization_GetSnapshot(&loc) == 0U) || (loc.valid == 0U))
    {
        return (int)BOARD_CHASSIS_ERR_LOCALIZATION;
    }
    target_yaw = Chassis_WrapAngle(loc.yaw + delta_yaw_rad);
    return (int)Chassis_MapResult(Board_Control_StartYawTarget(target_yaw, timeout_ms));
}

int Board_Chassis_Hold(uint32_t timeout_ms)
{
    if (s_initialized == 0U)
    {
        return (int)BOARD_CHASSIS_ERR_NOT_READY;
    }
    return (int)Chassis_MapResult(Board_Control_Hold(timeout_ms));
}

int Board_Chassis_SetVelocity(float vx_mps, float vy_mps, uint32_t timeout_ms)
{
    if (s_initialized == 0U)
    {
        return (int)BOARD_CHASSIS_ERR_NOT_READY;
    }
    return (int)Chassis_MapResult(Board_Control_StartVelocity(vx_mps, vy_mps, timeout_ms));
}

int Board_Chassis_UpdateTarget(float x_m, float y_m, uint32_t timeout_ms)
{
    if (s_initialized == 0U)
    {
        return (int)BOARD_CHASSIS_ERR_NOT_READY;
    }
    return (int)Chassis_MapResult(Board_Control_UpdateTarget(x_m, y_m, timeout_ms));
}

int Board_Chassis_UpdateVelocity(float vx_mps, float vy_mps)
{
    if (s_initialized == 0U)
    {
        return (int)BOARD_CHASSIS_ERR_NOT_READY;
    }
    return (int)Chassis_MapResult(Board_Control_UpdateVelocity(vx_mps, vy_mps));
}

int Board_Chassis_Stop(void)
{
    if (s_initialized == 0U)
    {
        return (int)BOARD_CHASSIS_ERR_NOT_READY;
    }
    Board_Control_Stop();
    return (int)BOARD_CHASSIS_OK;
}
