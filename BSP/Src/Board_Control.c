// 直行/横行 LQR 控制任务：EKF 快照 -> Model/Lqr -> 麦轮逆运动学 -> 四轮同步。
// 比赛场景基本不拐弯，yaw 在每条命令内保持当前值；位置模式只做车体系直行/横行。
#include "Board_Control.h"
#include "Board_Config.h"
#include "Board_Localization.h"
#include "Board_Motor.h"
#include "mecanum_ekf.h"
#include "mecanum_lqr.h"
#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"
#include "main.h"
#include <math.h>
#include <string.h>

// 控制任务只做 LQR/逆运动学/同步帧，栈不宜占满 40KB FreeRTOS heap（实测空闲约 7.8KB）。
#define BOARD_CONTROL_TASK_STACK   768U
#define BOARD_CONTROL_TASK_PRIO    5U
// 先做 0.5m/s 的 5×1m 精度测试：50Hz 控制/EKF + 50Hz 全同步 + 四轮全应答 + 异步 EKF 查询。
// 100Hz 全同步已用不动车 hold 验证 EKF 不再 abort，但 TEC 会升到 141，等精度测试后再升级。
#define BOARD_CONTROL_PERIOD_MS    20U
// 用户实测 10 的加速延迟过大；按 Emm42 语义 acc=0 不做加减速曲线，速度指令直接生效。
#define BOARD_CONTROL_ACC          0U
// ACC=0 时电机不做曲线；在控制层做快速轮速斜坡（0.5m/s 约 80~100ms 到位），
// 既减小提速延迟，又避免速度/ yaw 指令阶跃带来的 yaw 极限环。
#define BOARD_CONTROL_WHEEL_SLEW_RPM_S 8000.0f
// yaw 安全保护：偏差超过 25° 持续 500ms 立即停车（避免震荡/失控）。
#define BOARD_CONTROL_YAW_ABORT_DEG 25.0f
#define BOARD_CONTROL_YAW_ABORT_MS  500U
#define BOARD_CONTROL_PI           3.14159265358979323846f
#define BOARD_CONTROL_ARRIVE_M     0.008f  // 8 mm 到位判定
#define BOARD_CONTROL_ARRIVE_MPS   0.03f
#define BOARD_CONTROL_ARRIVE_DEG   2.0f
#define BOARD_CONTROL_SETTLE_MS    300U
#define BOARD_CONTROL_WHEEL_LOST_ABORT_MS 500U
#define BOARD_CONTROL_MAX_MOVE_M   3.0f
#define BOARD_CONTROL_MAX_VEL_MPS  0.5f
// 单轮电机上限 600rpm（Board_Motor 硬限制）；合成运动时四轮可能超限，
// 控制层按比例缩放四轮指令，而不是让 Board_Motor 直接报错中止。
// 0.5m/s 车体速度 → 轮端 124rpm → 电机 642rpm；750rpm 时 yaw 纠偏余量不足（1m 直行漂 21°），
// 提到 900rpm（轮端 0.7m/s）作为 0.5m/s 的纠偏/叠加余量。
#define BOARD_CONTROL_MAX_MOTOR_RPM 800.0f

typedef struct
{
    Board_Control_Mode_t mode;
    uint8_t auto_stop;
    float x_ref;
    float y_ref;
    float yaw_ref;
    float vx_ff;
    float vy_ff;
    uint32_t timeout_ms;
    uint32_t start_ms;
} Board_Control_Command_t;

static TaskHandle_t s_task;
static SemaphoreHandle_t s_mutex;
static mecanum_lqr_t s_lqr;
static mecanum_params_t s_params;
static Board_Control_Command_t s_cmd;
static Board_Control_Status_t s_status;
static uint8_t s_ready;
static uint8_t s_settle_active;
static uint32_t s_settle_start;
static uint32_t s_wheel_lost_since;
static uint32_t s_yaw_bad_since;
static float s_ramp_rpm[4];  // 控制层轮速斜坡（rpm）

static void Board_Control_Task(void *arg);

static void Board_Control_Lock(void)
{
    if (s_mutex != NULL)
    {
        (void)xSemaphoreTake(s_mutex, portMAX_DELAY);
    }
}

static void Board_Control_Unlock(void)
{
    if (s_mutex != NULL)
    {
        (void)xSemaphoreGive(s_mutex);
    }
}

static float Board_Control_Wrap(float angle)
{
    return atan2f(sinf(angle), cosf(angle));
}

static void Board_Control_Abort(Board_Control_Reason_t reason)
{
    // 先停再 disable：四轮立即停；只有明确 abort 时才调用。
    (void)Board_Motor_StopAll();
    (void)Board_Motor_EnableAll(0U, 0U);
    Board_Control_Lock();
    s_cmd.mode = BOARD_CONTROL_MODE_IDLE;
    s_status.active = 0U;
    s_status.mode = (uint8_t)BOARD_CONTROL_MODE_IDLE;
    s_status.reason = (uint8_t)reason;
    Board_Control_Unlock();
    s_settle_active = 0U;
    s_wheel_lost_since = 0U;
    s_yaw_bad_since = 0U;
    memset(s_ramp_rpm, 0, sizeof(s_ramp_rpm));
}

// 启动预检：EKF 必须在跑，且四轮 enable + 零速同步命令都能收到 02 ACK。
// 这一步只在命令启动时做一次；控制循环 100Hz 使用 wait_ack=0（不阻塞控制周期）。
static int Board_Control_Preflight(void)
{
    Board_Localization_Snapshot_t loc;
    float zero[4] = {0.0f, 0.0f, 0.0f, 0.0f};

    if ((Board_Localization_IsEnabled() == 0U) ||
        (Board_Localization_GetSnapshot(&loc) == 0U) ||
        (loc.enabled == 0U) || (loc.valid == 0U) || (loc.wheel_ok == 0U))
    {
        return BOARD_CONTROL_ERR_EKF;
    }
    if (Board_Motor_EnableAll(1U, 1U) != 0)
    {
        (void)Board_Motor_StopAll();
        (void)Board_Motor_EnableAll(0U, 0U);
        return BOARD_CONTROL_ERR_BUS;
    }
    if (Board_Motor_SetWheelRpmSync(zero, BOARD_CONTROL_ACC, 1U) != 0)
    {
        (void)Board_Motor_StopAll();
        (void)Board_Motor_EnableAll(0U, 0U);
        return BOARD_CONTROL_ERR_BUS;
    }
    // 预检的零速同步触发后电机保持 0；给任务一个 10ms 周期再下发第一帧。
    return BOARD_CONTROL_OK;
}

static int Board_Control_Begin(Board_Control_Mode_t mode, float x_ref,
                               float y_ref, float yaw_ref, float vx_ff,
                               float vy_ff, uint32_t timeout_ms,
                               uint8_t auto_stop)
{
    int rc;

    if (s_ready == 0U)
    {
        return BOARD_CONTROL_ERR_NOT_READY;
    }
    // 先停掉旧命令（如果正在跑）；随后预检，预检失败则保持停止。
    Board_Control_Stop();
    rc = Board_Control_Preflight();
    if (rc != BOARD_CONTROL_OK)
    {
        Board_Control_Lock();
        s_status.reason = (uint8_t)((rc == BOARD_CONTROL_ERR_EKF)
                                        ? BOARD_CONTROL_REASON_EKF
                                        : BOARD_CONTROL_REASON_BUS);
        Board_Control_Unlock();
        return rc;
    }

    Board_Control_Lock();
    s_cmd.mode = mode;
    s_cmd.auto_stop = auto_stop;
    s_cmd.x_ref = x_ref;
    s_cmd.y_ref = y_ref;
    s_cmd.yaw_ref = yaw_ref;
    s_cmd.vx_ff = vx_ff;
    s_cmd.vy_ff = vy_ff;
    s_cmd.timeout_ms = timeout_ms;
    s_cmd.start_ms = HAL_GetTick();
    s_status.active = 1U;
    s_status.mode = (uint8_t)mode;
    s_status.reason = (uint8_t)BOARD_CONTROL_REASON_NONE;
    s_status.timeout_ms = timeout_ms;
    s_status.x_ref = x_ref;
    s_status.y_ref = y_ref;
    s_status.yaw_ref = yaw_ref;
    s_status.elapsed_ms = 0U;
    Board_Control_Unlock();
    s_settle_active = 0U;
    s_wheel_lost_since = 0U;
    s_yaw_bad_since = 0U;
    memset(s_ramp_rpm, 0, sizeof(s_ramp_rpm));
    return BOARD_CONTROL_OK;
}

void Board_Control_Init(void)
{
    BaseType_t result;

    if (s_ready != 0U)
    {
        return;
    }
    s_mutex = xSemaphoreCreateMutex();
    configASSERT(s_mutex != NULL);

    s_params.track_m = BOARD_TRACK_WIDTH_M;
    s_params.wheelbase_m = BOARD_WHEELBASE_M;
    s_params.wheel_radius_m = BOARD_WHEEL_RADIUS_M;
    s_params.gear_ratio = BOARD_GEAR_RATIO;
    s_params.counts_per_motor_rev = BOARD_ENCODER_COUNTS_PER_REV;
    mecanum_lqr_init(&s_lqr);
    // 实车 50Hz 首测：默认 10ms K + kp=2.5/0.4m/s 在 1 拍延迟下超调（0.1m 走到 143mm）。
    // 按 dt=0.02s 重算的 K（DARE，tau=0.10s），并降低外环 kp/限速以适配实测延迟：
    // kp=1.0 1/s、max_vx/vy=0.25m/s；先求稳定到位，再逐步提速。
    s_lqr.dt = 0.02f;
    s_lqr.k[0][0] = 2.4495375f;
    s_lqr.k[0][1] = 0.0f;
    s_lqr.k[0][2] = 0.0f;
    s_lqr.k[0][3] = 0.0f;
    s_lqr.k[1][0] = 0.0f;
    s_lqr.k[1][1] = 2.4495375f;
    s_lqr.k[1][2] = 0.0f;
    s_lqr.k[1][3] = 0.0f;
    s_lqr.k[2][0] = 0.0f;
    s_lqr.k[2][1] = 0.0f;
    s_lqr.k[2][2] = 10.8339815f;
    s_lqr.k[2][3] = 1.9706708f;
    s_lqr.kp_x = 1.0f;
    s_lqr.kp_y = 1.0f;
    s_lqr.max_vx = 0.50f;
    s_lqr.max_vy = 0.50f;
    // 0.5m/s 时给 yaw 留轮速余量：max_omega 从 1.5 降到 1.0 rad/s（差速 ±0.105m/s），
    // 前进 0.5 + yaw 0.105 = 0.605m/s → 约 776rpm，低于 800rpm 上限，避免缩放削 yaw。
    s_lqr.max_omega = 1.0f;

    memset(&s_cmd, 0, sizeof(s_cmd));
    memset(&s_status, 0, sizeof(s_status));
    s_cmd.mode = BOARD_CONTROL_MODE_IDLE;
    s_status.reason = (uint8_t)BOARD_CONTROL_REASON_NONE;
    s_ready = 1U;

    result = xTaskCreate(Board_Control_Task, "ctrl", BOARD_CONTROL_TASK_STACK,
                         NULL, BOARD_CONTROL_TASK_PRIO, &s_task);
    configASSERT(result == pdPASS);
}

int Board_Control_StartMove(float dx_m, float dy_m, uint32_t timeout_ms)
{
    Board_Localization_Snapshot_t loc;
    float c;
    float s;
    float x_ref;
    float y_ref;

    if (!isfinite(dx_m) || !isfinite(dy_m) ||
        (fabsf(dx_m) > BOARD_CONTROL_MAX_MOVE_M) ||
        (fabsf(dy_m) > BOARD_CONTROL_MAX_MOVE_M) ||
        (timeout_ms < 100U))
    {
        return BOARD_CONTROL_ERR_ARG;
    }
    if ((Board_Localization_IsEnabled() == 0U) ||
        (Board_Localization_GetSnapshot(&loc) == 0U) ||
        (loc.enabled == 0U) || (loc.valid == 0U) || (loc.wheel_ok == 0U))
    {
        return BOARD_CONTROL_ERR_EKF;
    }

    c = cosf(loc.yaw);
    s = sinf(loc.yaw);
    x_ref = loc.x + c * dx_m - s * dy_m;
    y_ref = loc.y + s * dx_m + c * dy_m;
    return Board_Control_Begin(BOARD_CONTROL_MODE_POSITION, x_ref, y_ref,
                               loc.yaw, 0.0f, 0.0f, timeout_ms, 1U);
}

int Board_Control_StartVelocity(float vx_mps, float vy_mps, uint32_t timeout_ms)
{
    Board_Localization_Snapshot_t loc;

    if (!isfinite(vx_mps) || !isfinite(vy_mps) ||
        (fabsf(vx_mps) > BOARD_CONTROL_MAX_VEL_MPS) ||
        (fabsf(vy_mps) > BOARD_CONTROL_MAX_VEL_MPS) ||
        (timeout_ms < 100U))
    {
        return BOARD_CONTROL_ERR_ARG;
    }
    if ((Board_Localization_IsEnabled() == 0U) ||
        (Board_Localization_GetSnapshot(&loc) == 0U) ||
        (loc.enabled == 0U) || (loc.valid == 0U) || (loc.wheel_ok == 0U))
    {
        return BOARD_CONTROL_ERR_EKF;
    }
    return Board_Control_Begin(BOARD_CONTROL_MODE_VELOCITY, loc.x, loc.y,
                               loc.yaw, vx_mps, vy_mps, timeout_ms, 0U);
}

int Board_Control_Hold(uint32_t timeout_ms)
{
    Board_Localization_Snapshot_t loc;

    if ((Board_Localization_IsEnabled() == 0U) ||
        (Board_Localization_GetSnapshot(&loc) == 0U) ||
        (loc.enabled == 0U) || (loc.valid == 0U) || (loc.wheel_ok == 0U))
    {
        return BOARD_CONTROL_ERR_EKF;
    }
    return Board_Control_Begin(BOARD_CONTROL_MODE_POSITION, loc.x, loc.y,
                               loc.yaw, 0.0f, 0.0f, timeout_ms, 0U);
}

void Board_Control_Stop(void)
{
    if (s_ready == 0U)
    {
        return;
    }
    Board_Control_Lock();
    s_cmd.mode = BOARD_CONTROL_MODE_IDLE;
    s_status.active = 0U;
    s_status.mode = (uint8_t)BOARD_CONTROL_MODE_IDLE;
    s_status.reason = (uint8_t)BOARD_CONTROL_REASON_USER;
    Board_Control_Unlock();
    s_settle_active = 0U;
    s_wheel_lost_since = 0U;
    s_yaw_bad_since = 0U;
    memset(s_ramp_rpm, 0, sizeof(s_ramp_rpm));

    (void)Board_Motor_StopAll();
    (void)Board_Motor_EnableAll(0U, 0U);
}

uint8_t Board_Control_IsActive(void)
{
    uint8_t active;

    if (s_ready == 0U)
    {
        return 0U;
    }
    Board_Control_Lock();
    active = s_status.active;
    Board_Control_Unlock();
    return active;
}

uint8_t Board_Control_GetStatus(Board_Control_Status_t *out)
{
    if ((s_ready == 0U) || (out == NULL))
    {
        return 0U;
    }
    Board_Control_Lock();
    *out = s_status;
    Board_Control_Unlock();
    return 1U;
}

static void Board_Control_Task(void *arg)
{
    uint32_t send_cycle = 0U;

    (void)arg;

    for (;;)
    {
        Board_Control_Command_t cmd;
        Board_Localization_Snapshot_t loc;
        mecanum_pose_t pose;
        float vx_cmd = 0.0f;
        float vy_cmd = 0.0f;
        float omega_cmd = 0.0f;
        float wheel_mps[4];
        float wheel_rpm[4];
        uint32_t elapsed;
        uint32_t i;

        vTaskDelay(pdMS_TO_TICKS(BOARD_CONTROL_PERIOD_MS));
        if (s_ready == 0U)
        {
            continue;
        }
        Board_Control_Lock();
        cmd = s_cmd;
        Board_Control_Unlock();
        if (cmd.mode == BOARD_CONTROL_MODE_IDLE)
        {
            continue;
        }

        if ((Board_Localization_GetSnapshot(&loc) == 0U) ||
            (loc.enabled == 0U) || (loc.valid == 0U))
        {
            Board_Control_Abort(BOARD_CONTROL_REASON_EKF);
            continue;
        }
        // EKF 位置查询偶发 miss 时 wheel_ok 会短暂为 0（实测 100Hz 下约 10~20%），
        // 不能因单拍就 abort；允许 500ms 的轮速丢失窗口，期间靠陀螺预测。
        if (loc.wheel_ok == 0U)
        {
            if (s_wheel_lost_since == 0U)
            {
                s_wheel_lost_since = HAL_GetTick();
            }
            else if ((HAL_GetTick() - s_wheel_lost_since) >=
                     BOARD_CONTROL_WHEEL_LOST_ABORT_MS)
            {
                Board_Control_Abort(BOARD_CONTROL_REASON_EKF);
                continue;
            }
        }
        else
        {
            s_wheel_lost_since = 0U;
        }
        {
            const float yaw_err_now = Board_Control_Wrap(cmd.yaw_ref - loc.yaw);
            if (fabsf(yaw_err_now) >
                (BOARD_CONTROL_YAW_ABORT_DEG * BOARD_CONTROL_PI / 180.0f))
            {
                if (s_yaw_bad_since == 0U)
                {
                    s_yaw_bad_since = HAL_GetTick();
                }
                else if ((HAL_GetTick() - s_yaw_bad_since) >=
                         BOARD_CONTROL_YAW_ABORT_MS)
                {
                    Board_Control_Abort(BOARD_CONTROL_REASON_YAW);
                    continue;
                }
            }
            else
            {
                s_yaw_bad_since = 0U;
            }
        }

        pose.x = loc.x;
        pose.y = loc.y;
        pose.yaw = loc.yaw;
        if (mecanum_lqr_step(&s_lqr,
                             (cmd.mode == BOARD_CONTROL_MODE_VELOCITY)
                                 ? MECANUM_LQR_MODE_VELOCITY
                                 : MECANUM_LQR_MODE_POSITION,
                             cmd.x_ref, cmd.y_ref, cmd.yaw_ref,
                             cmd.vx_ff, cmd.vy_ff,
                             &pose, loc.vx, loc.vy, loc.omega,
                             &vx_cmd, &vy_cmd, &omega_cmd) != 0)
        {
            Board_Control_Abort(BOARD_CONTROL_REASON_LQR);
            continue;
        }

        mecanum_inverse(&s_params, vx_cmd, vy_cmd, omega_cmd, wheel_mps);
        {
            // 四轮最大轮端速度 = (600/5.18) * 2πR / 60 ≈ 0.467 m/s。
            // vx=vy=0.4 或叠加 omega 时合成轮速会超限；按比例缩放保持车体方向，
            // 避免 Board_Motor 因单轮 >600rpm 直接报错、控制任务中止。
            const float max_wheel_mps =
                (BOARD_CONTROL_MAX_MOTOR_RPM / BOARD_GEAR_RATIO) *
                (2.0f * BOARD_CONTROL_PI * BOARD_WHEEL_RADIUS_M / 60.0f);
            float peak = 0.0f;
            for (i = 0U; i < 4U; i++)
            {
                float mag = fabsf(wheel_mps[i]);
                if (mag > peak)
                {
                    peak = mag;
                }
            }
            if (peak > max_wheel_mps)
            {
                float scale = max_wheel_mps / peak;
                for (i = 0U; i < 4U; i++)
                {
                    wheel_mps[i] *= scale;
                }
            }
        }
        for (i = 0U; i < 4U; i++)
        {
            // 轮端线速度 m/s -> 轮端 rpm；Board_Motor 内部再乘 5.18 并处理轮向符号。
            wheel_rpm[i] = wheel_mps[i] * 60.0f /
                           (2.0f * BOARD_CONTROL_PI * BOARD_WHEEL_RADIUS_M);
        }
        {
            // 控制层快速斜坡：ACC=0 时避免轮速/yaw 指令阶跃；8000rpm/s 下 0.5m/s
            // 约 80ms 到位，比 Emm42 acc=10 的机械加速延迟小，同时给 yaw 环留相位裕度。
            const float max_delta =
                BOARD_CONTROL_WHEEL_SLEW_RPM_S *
                ((float)BOARD_CONTROL_PERIOD_MS / 1000.0f);
            for (i = 0U; i < 4U; i++)
            {
                float target = wheel_rpm[i];
                float current = s_ramp_rpm[i];
                if (target > (current + max_delta))
                {
                    target = current + max_delta;
                }
                else if (target < (current - max_delta))
                {
                    target = current - max_delta;
                }
                s_ramp_rpm[i] = target;
                wheel_rpm[i] = target;
            }
        }
        // 50Hz 稳定基线：每拍四轮同步触发，四轮应答异步回传。
        (void)send_cycle;
        if (Board_Motor_SetWheelRpmSync(wheel_rpm, BOARD_CONTROL_ACC, 0U) != 0)
        {
            continue;
        }

        elapsed = HAL_GetTick() - cmd.start_ms;
        Board_Control_Lock();
        s_status.elapsed_ms = elapsed;
        s_status.x = loc.x;
        s_status.y = loc.y;
        s_status.yaw = loc.yaw;
        s_status.vx = loc.vx;
        s_status.vy = loc.vy;
        s_status.omega = loc.omega;
        s_status.ex = cmd.x_ref - loc.x;
        s_status.ey = cmd.y_ref - loc.y;
        s_status.eyaw = Board_Control_Wrap(cmd.yaw_ref - loc.yaw);
        s_status.vx_cmd = vx_cmd;
        s_status.vy_cmd = vy_cmd;
        s_status.omega_cmd = omega_cmd;
        Board_Control_Unlock();

        if ((cmd.timeout_ms > 0U) && (elapsed >= cmd.timeout_ms))
        {
            Board_Control_Abort(BOARD_CONTROL_REASON_TIMEOUT);
            continue;
        }

        if (cmd.auto_stop != 0U)
        {
            float err = hypotf(cmd.x_ref - loc.x, cmd.y_ref - loc.y);
            float speed = hypotf(loc.vx, loc.vy);
            float yaw_err = fabsf(Board_Control_Wrap(cmd.yaw_ref - loc.yaw));

            if ((err < BOARD_CONTROL_ARRIVE_M) &&
                (speed < BOARD_CONTROL_ARRIVE_MPS) &&
                (yaw_err < (BOARD_CONTROL_ARRIVE_DEG * BOARD_CONTROL_PI / 180.0f)))
            {
                uint32_t now = HAL_GetTick();
                if (s_settle_active == 0U)
                {
                    s_settle_active = 1U;
                    s_settle_start = now;
                }
                else if ((now - s_settle_start) >= BOARD_CONTROL_SETTLE_MS)
                {
                    Board_Control_Abort(BOARD_CONTROL_REASON_TARGET);
                }
            }
            else
            {
                s_settle_active = 0U;
            }
        }
    }
}
