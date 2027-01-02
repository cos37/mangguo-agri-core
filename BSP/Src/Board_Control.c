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
// 70Hz 首测失败（fresh 0B 10 次、missed1212、TARGET 24s 未进），回退到当前最优 80Hz 级：
// 12ms≈83Hz，EKF 同步 12ms；执行器仍 50Hz sync（时间累计每 ≥20ms 发一次）。
#define BOARD_CONTROL_PERIOD_MS    12U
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
// 2026-12-31 高速测试：临时提高到 1.0m/s（最终仍按 0.5m/s 目标）；先确认电压/电流/CAN。
#define BOARD_CONTROL_MAX_VEL_MPS  1.0f
// 单轮电机上限 600rpm（Board_Motor 硬限制）；合成运动时四轮可能超限，
// 控制层按比例缩放四轮指令，而不是让 Board_Motor 直接报错中止。
// 0.5m/s 车体速度 → 轮端 124rpm → 电机 642rpm；750rpm 时 yaw 纠偏余量不足（1m 直行漂 21°），
// 提到 900rpm（轮端 0.7m/s）作为 0.5m/s 的纠偏/叠加余量。
#define BOARD_CONTROL_MAX_MOTOR_RPM 1500.0f

// 简单 PD+前馈（先验证 EKF；不使用 LQR）：
// - 位置模式：车体系位置 P 生成 v_base，v_cmd = v_base - kd_v * v_actual；
// - 速度模式：v_cmd = v_ff + kv*(v_ff - v_actual)（前馈）；
// - yaw 环：omega_ref = 0（定航向），omega_cmd = kp_yaw*e_yaw - kd_yaw*omega_actual；
//   e_yaw 的微分即 -omega_actual，因此这里是 PD + 0 前馈；若以后有 yaw 角速度前馈再叠加。
// 增益刻意保守：先保证不震荡，再谈 0.5m/s 的快速性。
#define BOARD_CONTROL_PD_KP_POS   0.80f
// 2027-01-01 刹车调参：增大速度阻尼（0.2→0.35）并单独给减速曲线 1.0m/s²。
#define BOARD_CONTROL_PD_KD_VEL   0.35f
#define BOARD_CONTROL_PD_KV       0.80f
// 2027-01-01 横向 PID 首测（KI=0.30、vy D=0.35）：lat55mm，仍差于 PD 的 38mm；PID 不保留。
// 已恢复 PD：KI=0、vy D=0.35。横向 I 项在 1m/s 动态摆动下收益为负。
#define BOARD_CONTROL_PD_KI_LAT   0.00f
#define BOARD_CONTROL_PD_LAT_I_LIMIT 0.040f
#define BOARD_CONTROL_PD_KD_VEL_LAT 0.35f
// 位置模式梯形速度前馈：减速段独立加速度，避免“刹不住”。
#define BOARD_CONTROL_PD_FF_ACCEL_MPS2 0.80f
#define BOARD_CONTROL_PD_FF_DECEL_MPS2 1.00f
// 2027-01-01 缓启动：对最终 vx/vy 指令做加速度限幅，起步不再从 0 阶跃到 1m/s。
// 1.5m/s² 约 0.67s 到 1m/s；减速限 4.0m/s² 保证收尾能刹住，避免冲过目标。
// 2027-01-01：5×1 往返实际终点 +20cm，用户判断起步仍冲；加速 1.5→1.0m/s²（约 1s 到 1m/s）。
#define BOARD_CONTROL_CMD_ACCEL_MPS2 0.50f
#define BOARD_CONTROL_CMD_DECEL_MPS2 4.00f
// 首测 kp=2.0/kd=0.35/max=0.8 在 0.5m/s 下追不上 yaw 扰动（1×300 中 yaw 4°→56°，被 25° 保护停车）；
// 这里按 LQR yaw 行的同量级放大到 kp=10/kd=2，先保证能压住航向；位置环仍保持软增益。
// 2027-01-01 yaw 阶跃调参最终值（30° step）：kp5/kd3.0/slew0.08/lpf0.20/db1.5°+0.10；
// 稳定无过冲，30° 约 2.3s 到 0°，max|omega|≈400mrad/s；200mm 平移 TARGET 2.192s/lat3mm。
#define BOARD_CONTROL_PD_KP_YAW   5.00f
#define BOARD_CONTROL_PD_KD_YAW   3.00f
#define BOARD_CONTROL_PD_MAX_OMEGA 1.00f
// PD 死区/滤波/指令斜率（之前只有到位判定 8mm/2°/30mm/s，控制器本身没有死区，
// 到点后仍按 10*e-2*w 打满，形成 yaw 速率极限环）：位置 6mm、yaw 2°、omega 0.20rad/s；
// omega 做一阶低通，omega_cmd 每拍最多变化 0.20rad/s（50Hz ≈10rad/s²），避免 bang-bang。
#define BOARD_CONTROL_PD_DEADBAND_M 0.004f
// 2027-01-01 横向巡航死区 1cm：远离目标时不对 <10mm 的横向误差做微修正，减少来回摆；
// 最后 10cm 仍回到 4mm，保证 8mm TARGET 判定能收敛。
#define BOARD_CONTROL_PD_LAT_DEADBAND_M 0.010f
#define BOARD_CONTROL_PD_LAT_DEADBAND_ZONE_M 0.10f
// 2027-01-01：yaw 死区 0.5°/0.05rad/s 在 80Hz 到点处仍会来回修，放宽到 1.0°/0.08rad/s；
// TARGET 判据仍是 2°/30mm/s，死区不会影响到位判定。
#define BOARD_CONTROL_PD_DEADBAND_DEG 1.5f
#define BOARD_CONTROL_PD_DEADBAND_OMEGA 0.10f
#define BOARD_CONTROL_PD_OMEGA_LPF 0.20f
// 0.08/拍（80Hz 级 12ms，约 6.7rad/s²）；0.10 以上会重新进入 ±600~1000 极限环。
#define BOARD_CONTROL_PD_OMEGA_SLEW 0.08f
// 控制器输出死区（LQR/PD 共用）：位置到点附近仍有 EKF 速度噪声/微小误差时，
// 不再让 vx/vy 或 omega 抖轮；yaw 死区同 PD：2°且 |omega|<0.2rad/s。
// 注意：位置 P=0.8 时 18mm 误差只有 14mm/s；若输出死区设 15mm/s 会把最后 18mm 全部吃掉，
// 导致控制停在 18mm 外永远不到 8mm 到位判定。输出死区只做抗速度噪声，取 2mm/s。
#define BOARD_CONTROL_OUT_DEADBAND_MPS 0.002f

typedef struct
{
    Board_Control_Mode_t mode;
    uint8_t auto_stop;
    uint8_t yaw_only;           // 1 = 原地 yaw 调参：跳过 yaw 大误差保护/缺轮 EKF 保护，不自动 TARGET
    float x_ref;
    float y_ref;
    float yaw_ref;
    float vx_ff;
    float vy_ff;
    uint32_t timeout_ms;
    uint32_t start_ms;
    uint32_t epoch;             // 每次目标更新递增；控制任务据此复位 settle/横向积分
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
static uint8_t s_wheel_lost;
static Board_Control_Trace_t s_trace[BOARD_CONTROL_TRACE_DEPTH];
static uint32_t s_trace_next;
static uint32_t s_trace_count;
static uint32_t s_yaw_bad_since;
static float s_ramp_rpm[4];  // 控制层轮速斜坡（rpm）
static uint8_t s_use_pd = 1U; // 2027-01-01 用户决定不用 LQR：默认 PD+FF，yaw 用 PD，横向 PI
static float s_omega_filt;    // PD yaw 的 omega 一阶低通
static float s_lat_i;         // 横向位置积分（m*s）
static float s_last_omega_cmd;
static float s_last_vx_cmd;
static float s_last_vy_cmd;
// yaw 环运行期参数（shell `yaw` 命令可调）；默认值来自上面的宏。
static float s_yaw_kp = BOARD_CONTROL_PD_KP_YAW;
static float s_yaw_kd = BOARD_CONTROL_PD_KD_YAW;
static float s_yaw_ki = 0.0f;
static float s_yaw_slew = BOARD_CONTROL_PD_OMEGA_SLEW;
static float s_yaw_lpf = BOARD_CONTROL_PD_OMEGA_LPF;
static float s_yaw_db_deg = BOARD_CONTROL_PD_DEADBAND_DEG;
static float s_yaw_db_omega = BOARD_CONTROL_PD_DEADBAND_OMEGA;
static float s_yaw_i;  // yaw 积分贡献（rad/s），默认 ki=0 时不累积
static uint32_t s_loop_last_tick;
static uint32_t s_sync_acc_ms;
static uint16_t s_loop_ms;
static uint16_t s_loop_max_ms;
static float s_max_lat_err;
static float s_max_yaw_err;
static float s_max_omega;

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

uint32_t Board_Control_GetTrace(Board_Control_Trace_t *out, uint32_t capacity)
{
    uint32_t count;
    uint32_t i;
    uint32_t first;
    if ((out == NULL) || (s_ready == 0U))
    {
        return 0U;
    }
    Board_Control_Lock();
    count = (capacity < s_trace_count) ? capacity : s_trace_count;
    first = s_trace_next + BOARD_CONTROL_TRACE_DEPTH - count;
    for (i = 0U; i < count; i++)
    {
        out[i] = s_trace[(first + i) % BOARD_CONTROL_TRACE_DEPTH];
    }
    Board_Control_Unlock();
    return count;
}

// 记录做决定时的同一份快照。起步/停车后预检要求本拍齐全，运行中才计连续缺轮时间。
static uint8_t Board_Control_CheckLoc(Board_Control_Check_t stage,
                                     Board_Localization_Snapshot_t *loc,
                                     uint8_t allow_wheel_lost)
{
    Board_Control_Trace_t row = {0};
    row.stage = (uint8_t)stage;
    row.read_ok = Board_Localization_GetSnapshot(loc);
    row.tick_ms = HAL_GetTick();
    if (row.read_ok != 0U)
    {
        row.age_ms = row.tick_ms - loc->last_update_ms;
        row.updates = loc->updates;
        row.missed = loc->missed;
        row.enabled = loc->enabled;
        row.valid = loc->valid;
        row.wheel_ok = loc->wheel_ok;
        row.pos_fresh_mask = loc->pos_fresh_mask;
        row.pos_query_fail_mask = loc->pos_query_fail_mask;
    }
    if ((stage != BOARD_CONTROL_CHECK_RUN) && (Board_Localization_IsEnabled() == 0U))
    {
        row.enabled = 0U;  // ekf stop 可早于下一次快照发布
    }
    if ((row.read_ok == 0U) || (row.enabled == 0U) || (row.valid == 0U))
    {
        row.rejected = 1U;
    }
    else if (stage != BOARD_CONTROL_CHECK_RUN)
    {
        row.rejected = (row.wheel_ok == 0U) ? 1U : 0U;
    }
    else if (row.wheel_ok != 0U)
    {
        s_wheel_lost = 0U;
    }
    else
    {
        if (s_wheel_lost == 0U)
        {
            s_wheel_lost_since = row.tick_ms;
            s_wheel_lost = 1U;
        }
        row.lost_ms = row.tick_ms - s_wheel_lost_since;
        row.rejected = (row.lost_ms >= BOARD_CONTROL_WHEEL_LOST_ABORT_MS) ? 1U : 0U;
        // yaw-only 调参时 yaw 由 HWT101 陀螺闭环，缺轮不应中断调参；位置可能漂移，由用户负责回中。
        if (allow_wheel_lost != 0U)
        {
            row.rejected = 0U;
        }
    }

    Board_Control_Lock();
    s_trace[s_trace_next] = row;
    s_trace_next = (s_trace_next + 1U) % BOARD_CONTROL_TRACE_DEPTH;
    if (s_trace_count < BOARD_CONTROL_TRACE_DEPTH)
    {
        s_trace_count++;
    }
    Board_Control_Unlock();
    return (row.rejected == 0U) ? 1U : 0U;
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
    s_wheel_lost = 0U;
    s_yaw_bad_since = 0U;
    memset(s_ramp_rpm, 0, sizeof(s_ramp_rpm));
    s_omega_filt = 0.0f;
    s_last_omega_cmd = 0.0f;
    s_last_vx_cmd = 0.0f;
    s_last_vy_cmd = 0.0f;
    s_yaw_i = 0.0f;
    s_lat_i = 0.0f;
}

// 启动预检：EKF 必须在跑，且四轮 enable + 零速同步命令都能收到 02 ACK。
// 这一步只在命令启动时做一次；控制循环 100Hz 使用 wait_ack=0（不阻塞控制周期）。
static int Board_Control_Preflight(void)
{
    Board_Localization_Snapshot_t loc;
    float zero[4] = {0.0f, 0.0f, 0.0f, 0.0f};

    if (Board_Control_CheckLoc(BOARD_CONTROL_CHECK_PREFLIGHT, &loc, 0U) == 0U)
    {
        return BOARD_CONTROL_ERR_EKF;
    }
    // 2027-01-01 去同步帧试验失败（约 1s 内 yaw 26°、lat 328mm、reason=EKF）；恢复 sync 预检。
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
                               uint8_t auto_stop, uint8_t yaw_only)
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
    s_cmd.yaw_only = yaw_only;
    s_cmd.x_ref = x_ref;
    s_cmd.y_ref = y_ref;
    s_cmd.yaw_ref = yaw_ref;
    s_cmd.vx_ff = vx_ff;
    s_cmd.vy_ff = vy_ff;
    s_cmd.timeout_ms = timeout_ms;
    s_cmd.start_ms = HAL_GetTick();
    s_cmd.epoch++;
    s_status.active = 1U;
    s_status.mode = (uint8_t)mode;
    s_status.reason = (uint8_t)BOARD_CONTROL_REASON_NONE;
    s_status.controller = (s_use_pd != 0U) ? 1U : 0U;
    s_status.timeout_ms = timeout_ms;
    s_status.x_ref = x_ref;
    s_status.y_ref = y_ref;
    s_status.yaw_ref = yaw_ref;
    s_status.elapsed_ms = 0U;
    Board_Control_Unlock();
    s_settle_active = 0U;
    s_wheel_lost = 0U;
    s_yaw_bad_since = 0U;
    memset(s_ramp_rpm, 0, sizeof(s_ramp_rpm));
    s_omega_filt = 0.0f;
    s_last_omega_cmd = 0.0f;
    s_last_vx_cmd = 0.0f;
    s_last_vy_cmd = 0.0f;
    s_yaw_i = 0.0f;
    s_lat_i = 0.0f;
    s_loop_last_tick = 0U;
    s_sync_acc_ms = 0U;
    s_loop_ms = 0U;
    s_loop_max_ms = 0U;
    s_max_lat_err = 0.0f;
    s_max_yaw_err = 0.0f;
    s_max_omega = 0.0f;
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
    // 2027-01-01 LQR v3：保留 v2 的 omega LPF/slew，但恢复 v1 的 yaw/omega 增益
    // （v2 降 yaw P 后 TARGET 通过但横向峰值从 23mm 恶化到 77mm）。
    s_lqr.k[2][2] = 10.8339815f;
    s_lqr.k[2][3] = 1.9706708f;
    s_lqr.kp_x = 1.0f;
    s_lqr.kp_y = 1.0f;
    s_lqr.max_vx = 1.00f;
    s_lqr.max_vy = 1.00f;
    // 0.5m/s 时给 yaw 留轮速余量：max_omega 从 1.5 降到 1.0 rad/s（差速 ±0.105m/s），
    // 前进 0.5 + yaw 0.105 = 0.605m/s → 约 776rpm，低于 800rpm 上限，避免缩放削 yaw。
    s_lqr.max_omega = 1.0f;

    memset(&s_cmd, 0, sizeof(s_cmd));
    memset(&s_status, 0, sizeof(s_status));
    s_cmd.mode = BOARD_CONTROL_MODE_IDLE;
    s_status.reason = (uint8_t)BOARD_CONTROL_REASON_NONE;
    // 复位后未启动任何动作时也显示真实默认控制器（s_use_pd=1 为 PD+FF）。
    s_status.controller = (s_use_pd != 0U) ? 1U : 0U;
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
    if (Board_Control_CheckLoc(BOARD_CONTROL_CHECK_START, &loc, 0U) == 0U)
    {
        return BOARD_CONTROL_ERR_EKF;
    }

    c = cosf(loc.yaw);
    s = sinf(loc.yaw);
    x_ref = loc.x + c * dx_m - s * dy_m;
    y_ref = loc.y + s * dx_m + c * dy_m;
    return Board_Control_Begin(BOARD_CONTROL_MODE_POSITION, x_ref, y_ref,
                               loc.yaw, 0.0f, 0.0f, timeout_ms, 1U, 0U);
}

int Board_Control_UpdateTarget(float x_ref, float y_ref, uint32_t timeout_ms)
{
    if (!isfinite(x_ref) || !isfinite(y_ref) || (timeout_ms < 100U))
    {
        return BOARD_CONTROL_ERR_ARG;
    }
    if (s_ready == 0U)
    {
        return BOARD_CONTROL_ERR_NOT_READY;
    }

    Board_Control_Lock();
    if ((s_status.active == 0U) ||
        (s_cmd.mode != BOARD_CONTROL_MODE_POSITION))
    {
        Board_Control_Unlock();
        return BOARD_CONTROL_ERR_NOT_READY;
    }
    s_cmd.x_ref = x_ref;
    s_cmd.y_ref = y_ref;
    s_cmd.timeout_ms = timeout_ms;
    s_cmd.start_ms = HAL_GetTick();
    s_cmd.auto_stop = 1U;
    s_cmd.epoch++;
    s_status.reason = (uint8_t)BOARD_CONTROL_REASON_NONE;
    s_status.timeout_ms = timeout_ms;
    s_status.x_ref = x_ref;
    s_status.y_ref = y_ref;
    s_status.elapsed_ms = 0U;
    Board_Control_Unlock();
    return BOARD_CONTROL_OK;
}

int Board_Control_UpdateVelocity(float vx_mps, float vy_mps)
{
    if (!isfinite(vx_mps) || !isfinite(vy_mps) ||
        (fabsf(vx_mps) > BOARD_CONTROL_MAX_VEL_MPS) ||
        (fabsf(vy_mps) > BOARD_CONTROL_MAX_VEL_MPS))
    {
        return BOARD_CONTROL_ERR_ARG;
    }
    if (s_ready == 0U)
    {
        return BOARD_CONTROL_ERR_NOT_READY;
    }

    Board_Control_Lock();
    if ((s_status.active == 0U) ||
        (s_cmd.mode != BOARD_CONTROL_MODE_VELOCITY))
    {
        Board_Control_Unlock();
        return BOARD_CONTROL_ERR_NOT_READY;
    }
    s_cmd.vx_ff = vx_mps;
    s_cmd.vy_ff = vy_mps;
    s_cmd.epoch++;
    s_status.reason = (uint8_t)BOARD_CONTROL_REASON_NONE;
    Board_Control_Unlock();
    return BOARD_CONTROL_OK;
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
    if (Board_Control_CheckLoc(BOARD_CONTROL_CHECK_START, &loc, 0U) == 0U)
    {
        return BOARD_CONTROL_ERR_EKF;
    }
    return Board_Control_Begin(BOARD_CONTROL_MODE_VELOCITY, loc.x, loc.y,
                               loc.yaw, vx_mps, vy_mps, timeout_ms, 0U, 0U);
}

int Board_Control_Hold(uint32_t timeout_ms)
{
    Board_Localization_Snapshot_t loc;

    if (Board_Control_CheckLoc(BOARD_CONTROL_CHECK_START, &loc, 0U) == 0U)
    {
        return BOARD_CONTROL_ERR_EKF;
    }
    return Board_Control_Begin(BOARD_CONTROL_MODE_POSITION, loc.x, loc.y,
                               loc.yaw, 0.0f, 0.0f, timeout_ms, 0U, 0U);
}

int Board_Control_StartYaw(float yaw_ref, uint32_t timeout_ms)
{
    Board_Localization_Snapshot_t loc;

    // timeout_ms=0 表示一直保持（直到 control/yaw stop）；否则至少 100ms。
    if (!isfinite(yaw_ref) || ((timeout_ms != 0U) && (timeout_ms < 100U)))
    {
        return BOARD_CONTROL_ERR_ARG;
    }
    if (Board_Control_CheckLoc(BOARD_CONTROL_CHECK_START, &loc, 0U) == 0U)
    {
        return BOARD_CONTROL_ERR_EKF;
    }
    // yaw 调参：auto_stop=0（到目标不 TARGET 停，持续闭环），yaw_only=1。
    return Board_Control_Begin(BOARD_CONTROL_MODE_POSITION, loc.x, loc.y,
                               Board_Control_Wrap(yaw_ref), 0.0f, 0.0f,
                               timeout_ms, 0U, 1U);
}

int Board_Control_StartYawTarget(float yaw_ref, uint32_t timeout_ms)
{
    Board_Localization_Snapshot_t loc;

    if (!isfinite(yaw_ref) || (timeout_ms < 100U))
    {
        return BOARD_CONTROL_ERR_ARG;
    }
    if (Board_Control_CheckLoc(BOARD_CONTROL_CHECK_START, &loc, 0U) == 0U)
    {
        return BOARD_CONTROL_ERR_EKF;
    }
    // 原地瞄准：大角度起步跳过 yaw 大误差保护；auto_stop=1 到角度/速度/位置判据后 TARGET。
    return Board_Control_Begin(BOARD_CONTROL_MODE_POSITION, loc.x, loc.y,
                               Board_Control_Wrap(yaw_ref), 0.0f, 0.0f,
                               timeout_ms, 1U, 1U);
}

int Board_Control_SetYawPid(float kp, float kd, float ki)
{
    if (!isfinite(kp) || !isfinite(kd) || !isfinite(ki) ||
        (kp < 0.0f) || (kp > 50.0f) || (kd < 0.0f) || (kd > 20.0f) ||
        (ki < 0.0f) || (ki > 20.0f))
    {
        return BOARD_CONTROL_ERR_ARG;
    }
    s_yaw_kp = kp;
    s_yaw_kd = kd;
    s_yaw_ki = ki;
    return BOARD_CONTROL_OK;
}

int Board_Control_SetYawDynamics(float slew, float lpf)
{
    if (!isfinite(slew) || !isfinite(lpf) ||
        (slew < 0.005f) || (slew > 2.0f) || (lpf < 0.01f) || (lpf > 1.0f))
    {
        return BOARD_CONTROL_ERR_ARG;
    }
    s_yaw_slew = slew;
    s_yaw_lpf = lpf;
    return BOARD_CONTROL_OK;
}

int Board_Control_SetYawDeadband(float deg, float omega)
{
    if (!isfinite(deg) || !isfinite(omega) ||
        (deg < 0.0f) || (deg > 5.0f) || (omega < 0.0f) || (omega > 0.5f))
    {
        return BOARD_CONTROL_ERR_ARG;
    }
    s_yaw_db_deg = deg;
    s_yaw_db_omega = omega;
    return BOARD_CONTROL_OK;
}

void Board_Control_GetYawPid(Board_Control_YawPid_t *out)
{
    if (out == NULL)
    {
        return;
    }
    out->kp = s_yaw_kp;
    out->kd = s_yaw_kd;
    out->ki = s_yaw_ki;
    out->slew = s_yaw_slew;
    out->lpf = s_yaw_lpf;
    out->db_deg = s_yaw_db_deg;
    out->db_omega = s_yaw_db_omega;
}

void Board_Control_ResetYawPid(void)
{
    s_yaw_kp = BOARD_CONTROL_PD_KP_YAW;
    s_yaw_kd = BOARD_CONTROL_PD_KD_YAW;
    s_yaw_ki = 0.0f;
    s_yaw_slew = BOARD_CONTROL_PD_OMEGA_SLEW;
    s_yaw_lpf = BOARD_CONTROL_PD_OMEGA_LPF;
    s_yaw_db_deg = BOARD_CONTROL_PD_DEADBAND_DEG;
    s_yaw_db_omega = BOARD_CONTROL_PD_DEADBAND_OMEGA;
    s_yaw_i = 0.0f;
}

void Board_Control_Stop(void)
{
    Board_Control_StopWithReason(BOARD_CONTROL_REASON_USER);
}

void Board_Control_StopWithReason(Board_Control_Reason_t reason)
{
    if (s_ready == 0U)
    {
        return;
    }
    Board_Control_Lock();
    s_cmd.mode = BOARD_CONTROL_MODE_IDLE;
    s_status.active = 0U;
    s_status.mode = (uint8_t)BOARD_CONTROL_MODE_IDLE;
    s_status.reason = (uint8_t)reason;
    Board_Control_Unlock();
    s_settle_active = 0U;
    s_wheel_lost = 0U;
    s_yaw_bad_since = 0U;
    memset(s_ramp_rpm, 0, sizeof(s_ramp_rpm));
    s_omega_filt = 0.0f;
    s_last_omega_cmd = 0.0f;
    s_last_vx_cmd = 0.0f;
    s_last_vy_cmd = 0.0f;
    s_yaw_i = 0.0f;
    s_lat_i = 0.0f;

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

void Board_Control_SetController(uint8_t use_pd)
{
    s_use_pd = (use_pd != 0U) ? 1U : 0U;
    if (s_ready != 0U)
    {
        Board_Control_Lock();
        s_status.controller = s_use_pd;
        Board_Control_Unlock();
    }
}

uint8_t Board_Control_GetController(void)
{
    return s_use_pd;
}

static void Board_Control_Task(void *arg)
{
    uint32_t send_cycle = 0U;
    uint32_t last_epoch = 0U;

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
        uint32_t loop_now;

        vTaskDelay(pdMS_TO_TICKS(BOARD_CONTROL_PERIOD_MS));
        loop_now = HAL_GetTick();
        if (s_loop_last_tick != 0U)
        {
            uint32_t loop_dt = loop_now - s_loop_last_tick;
            if (loop_dt > 0xFFFFU)
            {
                loop_dt = 0xFFFFU;
            }
            s_loop_ms = (uint16_t)loop_dt;
            if (s_loop_ms > s_loop_max_ms)
            {
                s_loop_max_ms = s_loop_ms;
            }
        }
        s_loop_last_tick = loop_now;
        if (s_ready == 0U)
        {
            continue;
        }
        Board_Control_Lock();
        cmd = s_cmd;
        Board_Control_Unlock();
        if (cmd.epoch != last_epoch)
        {
            // 连续换向：目标更新后清掉旧目标的 settle/横向积分，但保留速度斜坡连续性。
            last_epoch = cmd.epoch;
            s_settle_active = 0U;
            s_lat_i = 0.0f;
        }
        if (cmd.mode == BOARD_CONTROL_MODE_IDLE)
        {
            continue;
        }

        if (Board_Control_CheckLoc(BOARD_CONTROL_CHECK_RUN, &loc, cmd.yaw_only) == 0U)
        {
            Board_Control_Abort(BOARD_CONTROL_REASON_EKF);
            continue;
        }
        if (cmd.yaw_only == 0U)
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
        else
        {
            // 原地 yaw 调参允许大角度起步（例如 143° -> 0°），不被 25°/500ms 保护打断。
            s_yaw_bad_since = 0U;
        }

        pose.x = loc.x;
        pose.y = loc.y;
        pose.yaw = loc.yaw;
        if (s_use_pd != 0U)
        {
            // 简单 PD + 前馈（先验证 EKF）：不依赖 LQR 模型/增益。
            const float yaw_err = Board_Control_Wrap(cmd.yaw_ref - loc.yaw);
            s_omega_filt += s_yaw_lpf * (loc.omega - s_omega_filt);
            if (cmd.mode == BOARD_CONTROL_MODE_VELOCITY)
            {
                // 速度前馈 + 速度 P；yaw 用 PD 保持当前航向。
                vx_cmd = cmd.vx_ff +
                         BOARD_CONTROL_PD_KV * (cmd.vx_ff - loc.vx);
                vy_cmd = cmd.vy_ff +
                         BOARD_CONTROL_PD_KV * (cmd.vy_ff - loc.vy);
            }
            else
            {
                // 世界系位置误差转到车体系，外环位置 P；速度阻尼 D；无位置前馈。
                const float cos_y = cosf(loc.yaw);
                const float sin_y = sinf(loc.yaw);
                const float ex = cmd.x_ref - loc.x;
                const float ey = cmd.y_ref - loc.y;
                float e_bx = cos_y * ex + sin_y * ey;
                float e_by = -sin_y * ex + cos_y * ey;
                float vx_ref;
                float vy_ref;
                float ff_x = 0.0f;
                float ff_y = 0.0f;
                const float dt_s = (s_loop_ms > 0U) ? ((float)s_loop_ms * 0.001f) : 0.02f;
                const float rem = hypotf(e_bx, e_by);
                const float lat_db = (rem < BOARD_CONTROL_PD_LAT_DEADBAND_ZONE_M)
                                         ? BOARD_CONTROL_PD_DEADBAND_M
                                         : BOARD_CONTROL_PD_LAT_DEADBAND_M;
                if (fabsf(e_bx) < BOARD_CONTROL_PD_DEADBAND_M) { e_bx = 0.0f; }
                if (fabsf(e_by) < lat_db) { e_by = 0.0f; }
                if ((rem > BOARD_CONTROL_PD_DEADBAND_M) && (rem > 0.0f))
                {
                    float v_ff = sqrtf(2.0f * BOARD_CONTROL_PD_FF_DECEL_MPS2 * rem);
                    if (v_ff > s_lqr.max_vx) { v_ff = s_lqr.max_vx; }
                    // 2027-01-01：收尾区 100→200mm，让 1m/s 末段更早开始收力。
                    if (rem < 0.20f)
                    {
                        v_ff *= rem / 0.20f;
                    }
                    ff_x = v_ff * (e_bx / rem);
                    ff_y = v_ff * (e_by / rem);
                }
                // 横向 PI：只对车体系横向误差积分；死区内泄放，避免到点后残余积分阻止 TARGET。
                // 纵向仍 P + 速度 D；横向暂按用户要求试纯 PI（KD_VEL_LAT=0）。
                if (fabsf(e_by) > BOARD_CONTROL_PD_DEADBAND_M)
                {
                    float i_next = s_lat_i + e_by * dt_s;
                    if (i_next > BOARD_CONTROL_PD_LAT_I_LIMIT)
                    {
                        i_next = BOARD_CONTROL_PD_LAT_I_LIMIT;
                    }
                    else if (i_next < -BOARD_CONTROL_PD_LAT_I_LIMIT)
                    {
                        i_next = -BOARD_CONTROL_PD_LAT_I_LIMIT;
                    }
                    const float vy_unsat = ff_y + BOARD_CONTROL_PD_KP_POS * e_by +
                                           BOARD_CONTROL_PD_KI_LAT * i_next;
                    if (fabsf(vy_unsat) <= s_lqr.max_vy)
                    {
                        s_lat_i = i_next;
                    }
                }
                else
                {
                    s_lat_i *= 0.90f;
                }
                vx_ref = ff_x + BOARD_CONTROL_PD_KP_POS * e_bx;
                vy_ref = ff_y + BOARD_CONTROL_PD_KP_POS * e_by +
                         BOARD_CONTROL_PD_KI_LAT * s_lat_i;
                vx_cmd = vx_ref - BOARD_CONTROL_PD_KD_VEL * loc.vx;
                vy_cmd = vy_ref - BOARD_CONTROL_PD_KD_VEL_LAT * loc.vy;
            }
            if ((fabsf(yaw_err) <
                 (s_yaw_db_deg * BOARD_CONTROL_PI / 180.0f)) &&
                (fabsf(s_omega_filt) < s_yaw_db_omega))
            {
                omega_cmd = 0.0f;
                s_yaw_i *= 0.90f;
                if (fabsf(s_yaw_i) < 1e-4f)
                {
                    s_yaw_i = 0.0f;
                }
            }
            else
            {
                const float yaw_dt = (s_loop_ms > 0U)
                                         ? ((float)s_loop_ms * 0.001f)
                                         : ((float)BOARD_CONTROL_PERIOD_MS * 0.001f);
                s_yaw_i += s_yaw_ki * yaw_err * yaw_dt;
                if (s_yaw_i > 0.20f)
                {
                    s_yaw_i = 0.20f;
                }
                else if (s_yaw_i < -0.20f)
                {
                    s_yaw_i = -0.20f;
                }
                omega_cmd = s_yaw_kp * yaw_err - s_yaw_kd * s_omega_filt + s_yaw_i;
            }
            if (vx_cmd > s_lqr.max_vx) { vx_cmd = s_lqr.max_vx; }
            if (vx_cmd < -s_lqr.max_vx) { vx_cmd = -s_lqr.max_vx; }
            if (vy_cmd > s_lqr.max_vy) { vy_cmd = s_lqr.max_vy; }
            if (vy_cmd < -s_lqr.max_vy) { vy_cmd = -s_lqr.max_vy; }
            if (omega_cmd > BOARD_CONTROL_PD_MAX_OMEGA)
            {
                omega_cmd = BOARD_CONTROL_PD_MAX_OMEGA;
            }
            if (omega_cmd < -BOARD_CONTROL_PD_MAX_OMEGA)
            {
                omega_cmd = -BOARD_CONTROL_PD_MAX_OMEGA;
            }
            {
                float delta = omega_cmd - s_last_omega_cmd;
                if (delta > s_yaw_slew)
                {
                    omega_cmd = s_last_omega_cmd + s_yaw_slew;
                }
                else if (delta < -s_yaw_slew)
                {
                    omega_cmd = s_last_omega_cmd - s_yaw_slew;
                }
                s_last_omega_cmd = omega_cmd;
            }
        }
        else
        {
            // LQR 位置模式与 PD 共用同一梯形速度前馈，保证 1m/s A/B 对比公平。
            float lqr_ff_x = cmd.vx_ff;
            float lqr_ff_y = cmd.vy_ff;
            if (cmd.mode == BOARD_CONTROL_MODE_POSITION)
            {
                const float cos_y = cosf(loc.yaw);
                const float sin_y = sinf(loc.yaw);
                const float ex = cmd.x_ref - loc.x;
                const float ey = cmd.y_ref - loc.y;
                float e_bx = cos_y * ex + sin_y * ey;
                float e_by = -sin_y * ex + cos_y * ey;
                const float rem = hypotf(e_bx, e_by);
                if (fabsf(e_bx) < BOARD_CONTROL_PD_DEADBAND_M) { e_bx = 0.0f; }
                if (fabsf(e_by) < BOARD_CONTROL_PD_DEADBAND_M) { e_by = 0.0f; }
                lqr_ff_x = 0.0f;
                lqr_ff_y = 0.0f;
                if ((rem > BOARD_CONTROL_PD_DEADBAND_M) && (rem > 0.0f))
                {
                    float v_ff = sqrtf(2.0f * BOARD_CONTROL_PD_FF_DECEL_MPS2 * rem);
                    if (v_ff > s_lqr.max_vx) { v_ff = s_lqr.max_vx; }
                    if (rem < 0.20f) { v_ff *= rem / 0.20f; }
                    lqr_ff_x = v_ff * (e_bx / rem);
                    lqr_ff_y = v_ff * (e_by / rem);
                }
            }
            // LQR v4：不用 omega LPF（v3 的 LPF 相位滞后导致 yaw 峰值 21°），
            // 只保留输出 slew 和死区；反馈用原始 loc.omega。
            if (mecanum_lqr_step(&s_lqr,
                                 (cmd.mode == BOARD_CONTROL_MODE_VELOCITY)
                                     ? MECANUM_LQR_MODE_VELOCITY
                                     : MECANUM_LQR_MODE_POSITION,
                                 cmd.x_ref, cmd.y_ref, cmd.yaw_ref,
                                 lqr_ff_x, lqr_ff_y,
                                 &pose, loc.vx, loc.vy, loc.omega,
                                 &vx_cmd, &vy_cmd, &omega_cmd) != 0)
            {
                Board_Control_Abort(BOARD_CONTROL_REASON_LQR);
                continue;
            }
        }

        {
            // LQR 路径没有 PD 分支内部的死区；这里对 LQR 输出也做相同死区，
            // 避免到点附近仍持续打轮造成 yaw/位置极限环。
            const float yaw_err_out =
                Board_Control_Wrap(cmd.yaw_ref - loc.yaw);
            if (fabsf(vx_cmd) < BOARD_CONTROL_OUT_DEADBAND_MPS)
            {
                vx_cmd = 0.0f;
            }
            if (fabsf(vy_cmd) < BOARD_CONTROL_OUT_DEADBAND_MPS)
            {
                vy_cmd = 0.0f;
            }
            if ((fabsf(yaw_err_out) <
                 (BOARD_CONTROL_PD_DEADBAND_DEG * BOARD_CONTROL_PI / 180.0f)) &&
                (fabsf(loc.omega) < BOARD_CONTROL_PD_DEADBAND_OMEGA))
            {
                omega_cmd = 0.0f;
            }
        }

        // 2027-01-01：LQR 的 omega 指令也加与 PD 相同的每拍 0.20rad/s 斜率限制，
        // 否则 1m/s 时 yaw 指令阶跃会把车打进持续左右摆。
        if (s_use_pd == 0U)
        {
            float delta = omega_cmd - s_last_omega_cmd;
            if (delta > BOARD_CONTROL_PD_OMEGA_SLEW)
            {
                omega_cmd = s_last_omega_cmd + BOARD_CONTROL_PD_OMEGA_SLEW;
            }
            else if (delta < -BOARD_CONTROL_PD_OMEGA_SLEW)
            {
                omega_cmd = s_last_omega_cmd - BOARD_CONTROL_PD_OMEGA_SLEW;
            }
            s_last_omega_cmd = omega_cmd;
        }

        {
            // 缓启动：vx/vy 指令按加速度/减速度限幅，避免起步 0→1m/s 阶跃造成轮子打滑和 yaw 冲击。
            const float cmd_dt = (s_loop_ms > 0U)
                                     ? ((float)s_loop_ms * 0.001f)
                                     : ((float)BOARD_CONTROL_PERIOD_MS * 0.001f);
            const float dv_up = BOARD_CONTROL_CMD_ACCEL_MPS2 * cmd_dt;
            const float dv_dn = BOARD_CONTROL_CMD_DECEL_MPS2 * cmd_dt;
            // 2027-01-02 根因：原逻辑按“vx_cmd 增大/减小”选 accel/decel，方向一换就反了。
            // 倒车时刹车是 vx_cmd 从负值增大，会被 accel=0.5 限速 → 1m/s 要 2s 才能刹停，
            // 于是倒车冲过目标再回补；decel 4.0 根本未作用在倒车刹车上。
            // 改为按速度矢量幅值：幅值增大=加速，幅值减小=减速（正反向对称）。
            const float old_mag = hypotf(s_last_vx_cmd, s_last_vy_cmd);
            const float new_mag = hypotf(vx_cmd, vy_cmd);
            const float dv = (new_mag >= old_mag) ? dv_up : dv_dn;
            if (vx_cmd > (s_last_vx_cmd + dv)) { vx_cmd = s_last_vx_cmd + dv; }
            else if (vx_cmd < (s_last_vx_cmd - dv)) { vx_cmd = s_last_vx_cmd - dv; }
            if (vy_cmd > (s_last_vy_cmd + dv)) { vy_cmd = s_last_vy_cmd + dv; }
            else if (vy_cmd < (s_last_vy_cmd - dv)) { vy_cmd = s_last_vy_cmd - dv; }
            s_last_vx_cmd = vx_cmd;
            s_last_vy_cmd = vy_cmd;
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
        // 80Hz 控制 + 50Hz 同步执行：时间累计每 >=20ms 发一次四轮同步速度，
        // 非同步拍只更新控制/斜坡，不占 CAN。
        s_sync_acc_ms += BOARD_CONTROL_PERIOD_MS;
        (void)send_cycle;
        if (s_sync_acc_ms >= 20U)
        {
            s_sync_acc_ms -= 20U;
            if (Board_Motor_SetWheelRpmSync(wheel_rpm, BOARD_CONTROL_ACC, 0U) != 0)
            {
                continue;
            }
        }

        elapsed = HAL_GetTick() - cmd.start_ms;
        Board_Control_Lock();
        s_status.elapsed_ms = elapsed;
        s_status.x_ref = cmd.x_ref;
        s_status.y_ref = cmd.y_ref;
        s_status.yaw_ref = cmd.yaw_ref;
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
        s_status.loop_ms = s_loop_ms;
        s_status.loop_max_ms = s_loop_max_ms;
        s_status.omega_filt = s_omega_filt;
        {
            const float cos_y = cosf(loc.yaw);
            const float sin_y = sinf(loc.yaw);
            const float ex = cmd.x_ref - loc.x;
            const float ey = cmd.y_ref - loc.y;
            const float e_by = -sin_y * ex + cos_y * ey;
            const float yaw_err_abs =
                fabsf(Board_Control_Wrap(cmd.yaw_ref - loc.yaw));
            const float omega_abs = fabsf(loc.omega);
            if (fabsf(e_by) > s_max_lat_err) { s_max_lat_err = fabsf(e_by); }
            if (yaw_err_abs > s_max_yaw_err) { s_max_yaw_err = yaw_err_abs; }
            if (omega_abs > s_max_omega) { s_max_omega = omega_abs; }
        }
        s_status.max_lat_err = s_max_lat_err;
        s_status.max_yaw_err = s_max_yaw_err;
        s_status.max_omega = s_max_omega;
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
