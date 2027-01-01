// 50Hz 定位任务：3 状态位置 EKF（x,y,yaw）+ 四轮 Emm42 里程计 + LC307 光流 + HWT101。
// 2026-12-30 重构：不再把 vx/vy/omega 放进 EKF，位置不再用旧速度积分。
//   - 预测：四轮位置增量（车体系 dx/dy）转到世界系；缺轮时 dx=dy=0，位置保持；
//   - 光流：用 6.164cm 高度把 flow 转成位置增量，作为位置观测修正 x/y；
//   - yaw：HWT101 omega 预测、yaw 观测；
//   - vx/vy：只由 odom/光流瞬时速度滤波得到，供控制 D 项，不参与 EKF。
// 轮端换算/坐标约定见 Model/KF/inc/mecanum_ekf.h；几何参数见 Board_Config.h。
// 每拍只查 4 个位置（减少 CAN 帧数/丢帧），轮速由位置差/dt 得到；电流每 10 拍查一次。
// 任务默认关闭，Shell `ekf start` 后运行，`ekf stop` 让出台架总线。
#include "Board_Localization.h"
#include "Board_Config.h"
#include "Board_Motor.h"
#include "Board_Imu.h"
#include "Board_Flow.h"
#include "mecanum_ekf.h"
#include "mecanum_pos_ekf.h"
#include "main.h"
#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"
#include <math.h>
#include <string.h>

// 位置异步查询与控制均为 50Hz。
// 70Hz 试验失败，回退 80Hz 级：12ms≈83Hz EKF；关闭控制不用的电流查询帧。
#define LOC_PERIOD_MS          12U
#define LOC_TASK_STACK_WORDS   1024U
#define LOC_TASK_PRIO          4U
#define LOC_GYRO_MAX_AGE_MS    200U
#define LOC_DT_MAX             0.05f
// 缺轮时用上一拍有效车体速度短时外推 EKF 位置；最多 200ms，之后保持，避免长时积分漂移。
#define LOC_EXTRAP_MAX_MS      200.0f
#define LOC_PI                 3.14159265358979323846f
#define LOC_VEL_LPF            0.35f

static const mecanum_params_t s_params =
{
    .track_m = BOARD_TRACK_WIDTH_M,
    .wheelbase_m = BOARD_WHEELBASE_M,
    .wheel_radius_m = BOARD_WHEEL_RADIUS_M,
    .gear_ratio = BOARD_GEAR_RATIO,
    .counts_per_motor_rev = BOARD_ENCODER_COUNTS_PER_REV
};

// 轮序统一为 FL, FR, RL, RR；与 Board_Motor 的轮位枚举不同（RR/RL 顺序）。
// 2026-12-31 手动推车标定：flow 的 (left,forward) 与车体轴有约 28.5° 夹角。
// 先把 flow 的轴向符号转成车体 (left,forward)，再在车体系旋转 +ROT_DEG 对齐车体 x/y。
static void Loc_FlowToBody(const lc307_data_t *data, float *fwd, float *left)
{
    const float rot = BOARD_FLOW_ROT_DEG * (LOC_PI / 180.0f);
    const float c = cosf(rot);
    const float s = sinf(rot);
    const float f = data->flow_y_rad_s * BOARD_FLOW_FORWARD_SIGN;
    const float l = data->flow_x_rad_s * BOARD_FLOW_LEFT_SIGN;

    if (fwd != NULL)
    {
        *fwd = f * c + l * s;
    }
    if (left != NULL)
    {
        *left = l * c - f * s;
    }
}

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

// 异步查询：本拍只发下一轮位置查询（0x36），不等待；上一轮应答在下一拍开头收集。
// 这样即使 100Hz 同步速度帧/四轮应答让位置应答晚 1~2 拍，EKF 任务也不会阻塞或丢周期；
// 只有上一轮 4 轮位置都 fresh 才做轮速更新，否则该拍 wheel_ok=0（控制有 500ms 容忍）。
static uint8_t Loc_SendQueries(emm42_motor_t *motors[4], uint8_t query_current)
{
    uint32_t i;
    uint8_t failed = 0U;

    for (i = 0U; i < 4U; i++)
    {
        if ((motors[i] == NULL) || (emm42_motor_query_position(motors[i]) != 0))
        {
            failed |= (uint8_t)(1U << i);
        }
    }
    if (query_current != 0U)
    {
        for (i = 0U; i < 4U; i++)
        {
            if (motors[i] != NULL)
            {
                (void)emm42_motor_query_current(motors[i]);
            }
        }
    }
    return failed;
}

static void Loc_Task(void *arg)
{
    mecanum_pos_ekf_t ekf;
    mecanum_pose_t odom;
    emm42_motor_t *motors[4];
    int32_t prev_pos[4] = {0};
    uint8_t have_prev = 0U;
    uint8_t valid = 0U;
    uint32_t last_tick = 0U;
    uint32_t last_wheel_tick = 0U;
    uint32_t updates = 0U;
    uint32_t missed = 0U;
    float vx_body_filt = 0.0f;
    float vy_body_filt = 0.0f;
    float extrap_dx_sum = 0.0f;
    float extrap_dy_sum = 0.0f;
    float extrap_ms = 0.0f;
    uint8_t extrap_active = 0U;
    uint32_t last_flow_frames = 0U;
    uint32_t last_valid_flow_frames = 0U;
    uint32_t flow_proc_frames = 0U;
    uint32_t flow_skipped_frames = 0U;
    uint32_t flow_proc_time_us = 0U;
    float flow_sum_fwd_m = 0.0f;
    float flow_sum_left_m = 0.0f;
    uint8_t query_fail_mask = 0U;
    TickType_t last_wake = xTaskGetTickCount();

    (void)arg;
    mecanum_pos_ekf_init(&ekf);
    memset(&odom, 0, sizeof(odom));

    for (;;)
    {
        Board_Localization_Snapshot_t out;
        Board_Imu_Snapshot_t imu_snap;
        emm42_motor_snapshot_t ms[4];
        Board_Flow_Snapshot_t flow_snap;
        uint32_t now;
        uint8_t wheel_ok = 0U;
        uint8_t gyro_ok = 0U;
        uint8_t flow_ok = 0U;
        uint8_t flow_used = 0U;
        uint8_t flow_age = 0U;
        uint8_t extrapolated = 0U;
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
            query_fail_mask = 0U;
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

        motors[0] = Board_Motor_GetPosition(BOARD_MOTOR_FL);
        motors[1] = Board_Motor_GetPosition(BOARD_MOTOR_FR);
        motors[2] = Board_Motor_GetPosition(BOARD_MOTOR_RL);
        motors[3] = Board_Motor_GetPosition(BOARD_MOTOR_RR);
        // 查询会清 pos_fresh，且 canrx 可抢占本任务。每轮的标志、位置必须来自
        // 同一次读取，发下一批查询后不能再取本拍的位置。缺一轮也要采完其余轮。
        out.pos_query_fail_mask = query_fail_mask;
        for (i = 0U; i < 4U; i++)
        {
            if (motors[i] != NULL)
            {
                emm42_motor_get_snapshot(motors[i], &ms[i]);
                if (ms[i].pos_fresh != 0U)
                {
                    out.pos_fresh_mask |= (uint8_t)(1U << i);
                }
            }
        }
        wheel_ok = (out.pos_fresh_mask == 0x0FU) ? 1U : 0U;
        now = HAL_GetTick();
        // 100Hz 控制/EKF 下不再发控制不用的电流查询（0x27），把 CAN 带宽留给位置查询/速度同步。
        query_fail_mask = Loc_SendQueries(motors, 0U);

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

        // 光流快照：只有 ready + valid + 帧年龄新才算可用；是否“本轮有新帧”在下面判断。
        memset(&flow_snap, 0, sizeof(flow_snap));
        if ((Board_Flow_GetSnapshot(&flow_snap) != 0U) && (flow_snap.ready != 0U) &&
            (flow_snap.valid != 0U) && (flow_snap.last_frame_ms != 0U))
        {
            uint32_t fage = now - flow_snap.last_frame_ms;
            if (fage <= BOARD_FLOW_MAX_AGE_MS)
            {
                flow_ok = 1U;
                flow_age = (uint8_t)((fage > 255U) ? 255U : fage);
            }
        }

        // 复位/首次对齐：把世界系 yaw 对齐到当前 HWT101 yaw；位置从 0 开始。
        if (s_reset_request != 0U)
        {
            float yaw0 = gyro_ok ? gyro_yaw : 0.0f;
            s_reset_request = 0U;
            mecanum_pos_ekf_reset(&ekf, yaw0);
            memset(&odom, 0, sizeof(odom));
            odom.yaw = yaw0;
            updates = 0U;
            missed = 0U;
            have_prev = 0U;
            valid = 1U;
            last_tick = now;
            vx_body_filt = 0.0f;
            vy_body_filt = 0.0f;
            extrap_dx_sum = 0.0f;
            extrap_dy_sum = 0.0f;
            extrap_ms = 0.0f;
            extrap_active = 0U;
            last_flow_frames = flow_snap.frames;
            last_valid_flow_frames = flow_snap.valid_frames;
            flow_proc_frames = 0U;
            flow_skipped_frames = 0U;
            flow_proc_time_us = 0U;
            flow_sum_fwd_m = 0.0f;
            flow_sum_left_m = 0.0f;
            flow_used = 0U;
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

            /* 3 状态位置 EKF：先保存本轮起点，预测用 odom 位置增量；缺轮 dx=dy=0，
               位置保持，绝不再用旧速度积分。 */
            const float x_before = ekf.x[MECANUM_POS_EKF_X];
            const float y_before = ekf.x[MECANUM_POS_EKF_Y];
            float dx_body = 0.0f;
            float dy_body = 0.0f;
            float body_vx = 0.0f;
            float body_vy = 0.0f;
            float body_w = 0.0f;
            float omega_ekf = (gyro_ok != 0U) ? gyro_omega : 0.0f;
            uint8_t odom_step = 0U;

            if (wheel_ok != 0U)
            {
                float wheel_delta[4];
                float wheel_dt;

                // 位置采样可能隔了若干拍（CAN 丢帧）；轮速/odom 的实际时间间隔单独记录。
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
                                     s_wheel_sign[i] * BOARD_ODOM_SCALE;
                    wheel_mps[i] = wheel_delta[i] / wheel_dt;
                }
                mecanum_odom_step(&s_params, &odom, wheel_delta);
                mecanum_delta_to_body(&s_params, wheel_delta, &dx_body, &dy_body, &body_w);
                mecanum_forward(&s_params, wheel_mps, &body_vx, &body_vy, &body_w);
                odom_step = 1U;
                // 缺轮期间已经用上一拍速度外推了部分位移；恢复正常后把这部分从整段
                // 实际增量里扣掉，避免同一段位移被“外推 + 真实”重复计入。
                if (extrap_active != 0U)
                {
                    dx_body -= extrap_dx_sum;
                    dy_body -= extrap_dy_sum;
                    extrap_dx_sum = 0.0f;
                    extrap_dy_sum = 0.0f;
                    extrap_ms = 0.0f;
                    extrap_active = 0U;
                }
            }
            else
            {
                missed++;
                if (extrap_ms < LOC_EXTRAP_MAX_MS)
                {
                    // 缺轮外推：用上一拍有效 odom 车体速度积分一小段，塞进 EKF 预测。
                    // 只做预测、不做位置观测；fresh 恢复后用实际增量替换并重新同步。
                    dx_body = vx_body_filt * dt;
                    dy_body = vy_body_filt * dt;
                    extrap_dx_sum += dx_body;
                    extrap_dy_sum += dy_body;
                    extrap_ms += dt * 1000.0f;
                    extrap_active = 1U;
                    extrapolated = 1U;
                }
            }

            mecanum_pos_ekf_predict(&ekf, dx_body, dy_body, omega_ekf, dt);
            if (gyro_ok != 0U)
            {
                mecanum_pos_ekf_update_yaw(&ekf, gyro_yaw);
            }

            /* 光流：每帧都算一次体坐标位移（即使 FUSION=0 也做诊断统计）；
               只有 FUSION=1 才用 x_meas = 本轮起点 + 光流位移（世界系）更新 EKF。
               之前的 28.5° 安装角已由手持标定否定，ROT_DEG 现为 7.2°，
               由 Loc_FlowToBody 统一处理。 */
            if ((flow_ok != 0U) && (flow_snap.frames != last_flow_frames))
            {
                float flow_dt = (float)flow_snap.data.timespan_us / 1000000.0f;
                uint32_t new_valid;
                float fdx;
                float fdy;
                float fwd;
                float left;

                if ((flow_dt < 0.005f) || (flow_dt > 0.05f))
                {
                    flow_dt = dt;
                }
                Loc_FlowToBody(&flow_snap.data, &fwd, &left);
                fdx = fwd * BOARD_FLOW_HEIGHT_M * BOARD_FLOW_SCALE * flow_dt;
                fdy = left * BOARD_FLOW_HEIGHT_M * BOARD_FLOW_SCALE * flow_dt;

                /* valid 帧计数比 frames 更准：invalid 帧不参与融合。两次读取之间
                   若有 >1 个 valid 帧，当前代码只取最新帧，其余记入 skipped。 */
                new_valid = flow_snap.valid_frames - last_valid_flow_frames;
                if (new_valid == 0U)
                {
                    new_valid = 1U;
                }
                if (new_valid > 1U)
                {
                    flow_skipped_frames += new_valid - 1U;
                }
                last_valid_flow_frames = flow_snap.valid_frames;
                flow_proc_frames++;
                flow_proc_time_us += (uint32_t)(flow_dt * 1000000.0f);
                flow_sum_fwd_m += fdx;
                flow_sum_left_m += fdy;

                if (BOARD_FLOW_FUSION != 0U)
                {
                    float cy = cosf(ekf.x[MECANUM_POS_EKF_YAW]);
                    float sy = sinf(ekf.x[MECANUM_POS_EKF_YAW]);
                    float wx = cy * fdx - sy * fdy;
                    float wy = sy * fdx + cy * fdy;

                    mecanum_pos_ekf_update_flow(&ekf, x_before + wx, y_before + wy);
                    flow_used = 1U;
                }
                last_flow_frames = flow_snap.frames;
            }

            /* 控制 D 项用的速度：odom 优先，缺轮时用光流，二者都没有就衰减；
               这些值不进入位置 EKF。 */
            {
                float target_vx = 0.0f;
                float target_vy = 0.0f;
                uint8_t have_vel = 0U;

                if (odom_step != 0U)
                {
                    target_vx = body_vx;
                    target_vy = body_vy;
                    have_vel = 1U;
                }
                else if ((BOARD_FLOW_FUSION != 0U) && (flow_ok != 0U))
                {
                    float fwd;
                    float left;

                    Loc_FlowToBody(&flow_snap.data, &fwd, &left);
                    target_vx = fwd * BOARD_FLOW_HEIGHT_M * BOARD_FLOW_SCALE;
                    target_vy = left * BOARD_FLOW_HEIGHT_M * BOARD_FLOW_SCALE;
                    have_vel = 1U;
                }
                if (have_vel != 0U)
                {
                    vx_body_filt += LOC_VEL_LPF * (target_vx - vx_body_filt);
                    vy_body_filt += LOC_VEL_LPF * (target_vy - vy_body_filt);
                }
                else
                {
                    vx_body_filt *= 0.7f;
                    vy_body_filt *= 0.7f;
                }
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

        out.x = ekf.x[MECANUM_POS_EKF_X];
        out.y = ekf.x[MECANUM_POS_EKF_Y];
        out.yaw = ekf.x[MECANUM_POS_EKF_YAW];
        // 控制 D 项用的速度（odom/光流滤波），不是 EKF 状态。
        out.vx = vx_body_filt;
        out.vy = vy_body_filt;
        out.omega = (gyro_ok != 0U) ? gyro_omega : 0.0f;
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
        out.extrapolated = extrapolated;
        out.extrap_ms = (uint16_t)((extrap_ms > 65535.0f) ? 65535.0f : extrap_ms);
        out.valid = valid;
        out.dt = dt_used;
        out.flow_ok = flow_ok;
        out.flow_used = flow_used;
        out.flow_age_ms = flow_age;
        out.flow_frames = flow_snap.frames;
        out.flow_proc_frames = flow_proc_frames;
        out.flow_skipped_frames = flow_skipped_frames;
        out.flow_proc_time_us = flow_proc_time_us;
        out.flow_sum_fwd_m = flow_sum_fwd_m;
        out.flow_sum_left_m = flow_sum_left_m;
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
