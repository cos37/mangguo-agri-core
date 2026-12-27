// 100Hz 定位任务：四轮 Emm42 里程计 + HWT101 陀螺仪 6 状态 EKF。
// 轮端换算/坐标约定见 Model/KF/inc/mecanum_ekf.h；几何参数见 Board_Config.h。
// 说明：目前是“轮式里程计 + 陀螺仪”融合，LC307 光流尚未接入。
// 每拍只查 4 个位置（减少 CAN 帧数/丢帧），轮速由位置差/dt 得到；电流每 10 拍查一次。
// 任务默认关闭，Shell `ekf start` 后运行，`ekf stop` 让出台架总线。
#include "Board_Localization.h"
#include "Board_Config.h"
#include "Board_Motor.h"
#include "Board_Imu.h"
#include "mecanum_ekf.h"
#include "main.h"
#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"
#include <math.h>
#include <string.h>

#define LOC_PERIOD_MS          10U
// 控制预检/同步帧会短暂占用 CAN；单拍位置查询失败不应停 1s。
// 放宽到 15ms、失败后 100ms 重试，EKF 可由陀螺预测跨过短暂窗口。
#define LOC_QUERY_WAIT_MS      15U
#define LOC_WHEEL_RETRY_MS     100U
#define LOC_TASK_STACK_WORDS   1024U
#define LOC_TASK_PRIO          4U
#define LOC_GYRO_MAX_AGE_MS    200U
#define LOC_DT_MAX             0.05f
#define LOC_PI                 3.14159265358979323846f

static const mecanum_params_t s_params =
{
    .track_m = BOARD_TRACK_WIDTH_M,
    .wheelbase_m = BOARD_WHEELBASE_M,
    .wheel_radius_m = BOARD_WHEEL_RADIUS_M,
    .gear_ratio = BOARD_GEAR_RATIO,
    .counts_per_motor_rev = BOARD_ENCODER_COUNTS_PER_REV
};

// 轮序统一为 FL, FR, RL, RR；与 Board_Motor 的轮位枚举不同（RR/RL 顺序）。
static const float s_wheel_sign[4] =
{
    BOARD_WHEEL_SIGN_FL, BOARD_WHEEL_SIGN_FR,
    BOARD_WHEEL_SIGN_RL, BOARD_WHEEL_SIGN_RR
};

static Board_Localization_Snapshot_t s_snapshot;
static SemaphoreHandle_t s_lock;
static volatile uint8_t s_enabled;
static volatile uint8_t s_reset_request;

static void Loc_Publish(const Board_Localization_Snapshot_t *snap)
{
    if (s_lock == NULL)
    {
        return;
    }
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(10U)) != pdTRUE)
    {
        return;
    }
    s_snapshot = *snap;
    xSemaphoreGive(s_lock);
}

// 每拍连续发 4 轮位置查询（0x36），可选再发 4 条电流查询（0x27，10Hz）。
// 只等位置 fresh；轮速由位置差/dt 计算，避免 100Hz 下 12 条查询/应答挤爆 CAN。
// 超时 5ms；总线无应答时由上层 1s 退避，不拖死 100Hz 周期。
static uint8_t Loc_QueryAll(emm42_motor_t *motors[4], uint8_t query_current)
{
    uint32_t i;
    uint32_t start = HAL_GetTick();

    for (i = 0U; i < 4U; i++)
    {
        if (motors[i] == NULL)
        {
            return 0U;
        }
        (void)emm42_motor_query_position(motors[i]);
    }
    if (query_current != 0U)
    {
        for (i = 0U; i < 4U; i++)
        {
            (void)emm42_motor_query_current(motors[i]);
        }
    }

    for (;;)
    {
        uint8_t all_ok = 1U;
        for (i = 0U; i < 4U; i++)
        {
            emm42_motor_snapshot_t snap;
            emm42_motor_get_snapshot(motors[i], &snap);
            if (snap.pos_fresh == 0U)
            {
                all_ok = 0U;
                break;
            }
        }
        if (all_ok != 0U)
        {
            return 1U;
        }
        if ((HAL_GetTick() - start) >= LOC_QUERY_WAIT_MS)
        {
            return 0U;
        }
        vTaskDelay(pdMS_TO_TICKS(1U));
    }
}

static void Loc_Task(void *arg)
{
    mecanum_ekf_t ekf;
    mecanum_pose_t odom;
    emm42_motor_t *motors[4];
    int32_t prev_pos[4] = {0};
    uint8_t have_prev = 0U;
    uint8_t valid = 0U;
    uint32_t last_tick = 0U;
    uint32_t last_wheel_tick = 0U;
    uint32_t wheel_retry_tick = 0U;
    uint32_t updates = 0U;
    uint32_t missed = 0U;
    TickType_t last_wake = xTaskGetTickCount();

    (void)arg;
    mecanum_ekf_init(&ekf);
    memset(&odom, 0, sizeof(odom));

    for (;;)
    {
        Board_Localization_Snapshot_t out;
        Board_Imu_Snapshot_t imu_snap;
        emm42_motor_snapshot_t ms[4];
        uint32_t now;
        uint8_t wheel_ok = 0U;
        uint8_t gyro_ok = 0U;
        float gyro_yaw = 0.0f;
        float gyro_omega = 0.0f;
        float dt_used = 0.0f;
        float wheel_mps[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        uint32_t gyro_age = 0U;
        uint32_t i;

        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(LOC_PERIOD_MS));

        memset(&out, 0, sizeof(out));
        memset(ms, 0, sizeof(ms));
        out.enabled = s_enabled;

        if (s_enabled == 0U)
        {
            // 停用时保留旧位姿方便查看，但不发任何 CAN 查询。
            if (s_lock != NULL)
            {
                if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(10U)) == pdTRUE)
                {
                    out = s_snapshot;
                    out.enabled = 0U;
                    xSemaphoreGive(s_lock);
                }
            }
            Loc_Publish(&out);
            continue;
        }

        now = HAL_GetTick();
        motors[0] = Board_Motor_GetPosition(BOARD_MOTOR_FL);
        motors[1] = Board_Motor_GetPosition(BOARD_MOTOR_FR);
        motors[2] = Board_Motor_GetPosition(BOARD_MOTOR_RL);
        motors[3] = Board_Motor_GetPosition(BOARD_MOTOR_RR);
        // 无电机/总线无应答时不要每 10ms 卡在 5ms 发送超时里：失败后 1s 再试；
        // 陀螺仪仍按 100Hz 更新，EKF 继续预测。
        if (now >= wheel_retry_tick)
        {
            wheel_ok = Loc_QueryAll(motors, ((updates % 10U) == 0U) ? 1U : 0U);
            if (wheel_ok == 0U)
            {
                wheel_retry_tick = now + LOC_WHEEL_RETRY_MS;
            }
        }
        now = HAL_GetTick();
        for (i = 0U; i < 4U; i++)
        {
            if (motors[i] != NULL)
            {
                emm42_motor_get_snapshot(motors[i], &ms[i]);
            }
        }

        // 必须同时有 yaw 和 omega 帧；只有角速度时不能把 yaw=0 当成有效测量。
        if ((Board_Imu_GetSnapshot(&imu_snap) != 0U) && (imu_snap.ready != 0U) &&
            (imu_snap.yaw_frames > 0U) && (imu_snap.omega_frames > 0U) &&
            (imu_snap.last_frame_ms != 0U))
        {
            gyro_age = now - imu_snap.last_frame_ms;
            if (gyro_age <= LOC_GYRO_MAX_AGE_MS)
            {
                gyro_ok = 1U;
                gyro_yaw = mecanum_wrap_pi(imu_snap.yaw_deg * (LOC_PI / 180.0f) *
                                           BOARD_IMU_YAW_SIGN);
                gyro_omega = imu_snap.omega_rad_s * BOARD_IMU_OMEGA_SIGN;
            }
        }

        // 复位/首次对齐：把世界系 yaw 对齐到当前 HWT101 yaw；位置从 0 开始。
        if (s_reset_request != 0U)
        {
            float yaw0 = gyro_ok ? gyro_yaw : 0.0f;
            s_reset_request = 0U;
            mecanum_ekf_reset(&ekf, yaw0);
            memset(&odom, 0, sizeof(odom));
            odom.yaw = yaw0;
            updates = 0U;
            missed = 0U;
            have_prev = 0U;
            valid = 1U;
            last_tick = now;
            wheel_retry_tick = 0U;
            if (wheel_ok != 0U)
            {
                for (i = 0U; i < 4U; i++)
                {
                    prev_pos[i] = ms[i].real_position;
                }
                have_prev = 1U;
                last_wheel_tick = now;
            }
        }
        else if (have_prev != 0U)
        {
            float dt = (float)(now - last_tick) / 1000.0f;
            if (dt < 0.001f)
            {
                dt = 0.001f;
            }
            if (dt > LOC_DT_MAX)
            {
                dt = LOC_DT_MAX;
            }
            dt_used = dt;

            mecanum_ekf_predict(&ekf, dt);
            if (gyro_ok != 0U)
            {
                mecanum_ekf_update_gyro(&ekf, gyro_omega, gyro_yaw);
            }
            if (wheel_ok != 0U)
            {
                float wheel_delta[4];
                float wheel_dt;
                float body_vx;
                float body_vy;
                float body_w;

                // 位置采样可能隔了若干拍（CAN 丢帧）；轮速必须除以“上次有效位置到本次”
                // 的实际时间，不能用当前 10ms 周期 dt，否则会把速度放大数倍。
                wheel_dt = (float)(now - last_wheel_tick) / 1000.0f;
                if (wheel_dt < 0.001f)
                {
                    wheel_dt = 0.001f;
                }
                if (wheel_dt > 0.5f)
                {
                    wheel_dt = 0.5f;
                }
                last_wheel_tick = now;
                for (i = 0U; i < 4U; i++)
                {
                    int32_t delta = ms[i].real_position - prev_pos[i];
                    prev_pos[i] = ms[i].real_position;
                    wheel_delta[i] = mecanum_counts_to_m(&s_params, (float)delta) *
                                     s_wheel_sign[i];
                    wheel_mps[i] = wheel_delta[i] / wheel_dt;
                }
                mecanum_odom_step(&s_params, &odom, wheel_delta);
                mecanum_forward(&s_params, wheel_mps, &body_vx, &body_vy, &body_w);
                // 间隔太长的平均速度已不可信，EKF 只用预测/陀螺仪，等下一次有效位置。
                if (wheel_dt <= 0.10f)
                {
                    mecanum_ekf_update_wheel(&ekf, body_vx, body_vy, body_w);
                }
            }
            else
            {
                missed++;
            }
            updates++;
            last_tick = now;
        }
        else if (wheel_ok != 0U)
        {
            // 上一拍没有有效位置（例如上电后刚收到轮速），先建立位置基准。
            for (i = 0U; i < 4U; i++)
            {
                prev_pos[i] = ms[i].real_position;
            }
            have_prev = 1U;
            last_tick = now;
            last_wheel_tick = now;
        }
        else
        {
            last_tick = now;
            missed++;
        }

        out.x = ekf.x[MECANUM_EKF_X];
        out.y = ekf.x[MECANUM_EKF_Y];
        out.yaw = ekf.x[MECANUM_EKF_YAW];
        out.vx = ekf.x[MECANUM_EKF_VX];
        out.vy = ekf.x[MECANUM_EKF_VY];
        out.omega = ekf.x[MECANUM_EKF_OMEGA];
        out.odom_x = odom.x;
        out.odom_y = odom.y;
        out.odom_yaw = odom.yaw;
        out.gyro_yaw = gyro_yaw;
        out.gyro_omega = gyro_omega;
        out.gyro_age_ms = gyro_age;
        out.updates = updates;
        out.missed = missed;
        out.last_update_ms = now;
        out.gyro_ok = gyro_ok;
        out.wheel_ok = wheel_ok;
        out.valid = valid;
        out.dt = dt_used;
        for (i = 0U; i < 4U; i++)
        {
            out.wheel_pos[i] = ms[i].real_position;
            out.current_ma[i] = ms[i].phase_current_ma;
            if (wheel_ok != 0U)
            {
                out.wheel_mps[i] = wheel_mps[i];
            }
        }
        Loc_Publish(&out);
    }
}

void Board_Localization_Init(void)
{
    memset(&s_snapshot, 0, sizeof(s_snapshot));
    s_enabled = (BOARD_EKF_AUTO_START != 0U) ? 1U : 0U;
    s_reset_request = 1U;
    s_lock = xSemaphoreCreateMutex();
    configASSERT(s_lock != NULL);
    if (s_lock == NULL)
    {
        return;
    }
    {
        BaseType_t result = xTaskCreate(Loc_Task, "ekf", LOC_TASK_STACK_WORDS,
                                        NULL, LOC_TASK_PRIO, NULL);
        configASSERT(result == pdPASS);
    }
}

void Board_Localization_RequestReset(void)
{
    s_reset_request = 1U;
}

void Board_Localization_SetEnabled(uint8_t enable)
{
    if ((enable != 0U) && (s_enabled == 0U))
    {
        s_reset_request = 1U;
    }
    s_enabled = (enable != 0U) ? 1U : 0U;
}

uint8_t Board_Localization_IsEnabled(void)
{
    return s_enabled;
}

uint8_t Board_Localization_GetSnapshot(Board_Localization_Snapshot_t *out)
{
    if ((out == NULL) || (s_lock == NULL))
    {
        return 0U;
    }
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(10U)) != pdTRUE)
    {
        return 0U;
    }
    *out = s_snapshot;
    xSemaphoreGive(s_lock);
    return 1U;
}
