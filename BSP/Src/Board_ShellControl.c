// LQR 直行/横行控制台命令。只做命令解析和状态显示；控制循环在 Board_Control.c。
#include "Board_Shell.h"
#include "Board_Control.h"
#include "Board_ControlTest.h"
#include "Board_Localization.h"
#include "shell.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define SHELL_CONTROL_DEFAULT_MOVE_MS 10000
#define SHELL_CONTROL_DEFAULT_VEL_MS  3000

static int ShellControl_ParseLong(const char *text, long *value)
{
    char *end = NULL;
    long parsed;

    if ((text == NULL) || (*text == '\0') || (value == NULL))
    {
        return -1;
    }
    parsed = strtol(text, &end, 0);
    if ((end == NULL) || (*end != '\0'))
    {
        return -1;
    }
    *value = parsed;
    return 0;
}

static int ShellControl_Report(Shell *shell, int rc)
{
    switch (rc)
    {
        case BOARD_CONTROL_OK:
            return 0;
        case BOARD_CONTROL_ERR_ARG:
            shellPrint(shell, "control: bad argument/range\r\n");
            break;
        case BOARD_CONTROL_ERR_EKF:
            shellPrint(shell, "control: EKF not ready; run 'ekf start' and check wheel ok\r\n");
            break;
        case BOARD_CONTROL_ERR_BUS:
            shellPrint(shell, "control: CAN preflight failed (enable/sync ACK); check 120R termination/wiring\r\n");
            break;
        case BOARD_CONTROL_ERR_NOT_READY:
            shellPrint(shell, "control: task not initialized\r\n");
            break;
        default:
            shellPrint(shell, "control: failed rc=%d\r\n", rc);
            break;
    }
    return -1;
}

static const char *ShellControl_ModeName(uint8_t mode)
{
    switch ((Board_Control_Mode_t)mode)
    {
        case BOARD_CONTROL_MODE_VELOCITY:
            return "VEL";
        case BOARD_CONTROL_MODE_POSITION:
            return "POS";
        case BOARD_CONTROL_MODE_IDLE:
        default:
            return "IDLE";
    }
}

static const char *ShellControl_ReasonName(uint8_t reason)
{
    switch ((Board_Control_Reason_t)reason)
    {
        case BOARD_CONTROL_REASON_USER:
            return "USER";
        case BOARD_CONTROL_REASON_TARGET:
            return "TARGET";
        case BOARD_CONTROL_REASON_TIMEOUT:
            return "TIMEOUT";
        case BOARD_CONTROL_REASON_EKF:
            return "EKF";
        case BOARD_CONTROL_REASON_BUS:
            return "BUS";
        case BOARD_CONTROL_REASON_LQR:
            return "LQR";
        case BOARD_CONTROL_REASON_YAW:
            return "YAW";
        case BOARD_CONTROL_REASON_NONE:
        default:
            return "NONE";
    }
}

static const char *ShellControl_ShapeName(uint8_t shape)
{
    switch ((Board_Shape_t)shape)
    {
        case BOARD_SHAPE_RECT:
            return "rect";
        case BOARD_SHAPE_STAR:
            return "star";
        case BOARD_SHAPE_HEART:
            return "heart";
        case BOARD_SHAPE_HEART_VEL:
            return "heart_vel";
        case BOARD_SHAPE_SQUARE:
        default:
            return "square";
    }
}

static void ShellControl_ShapeHelp(Shell *shell)
{
    shellPrint(shell,
               "usage: control shape rect [w_mm 200..2000] [h_mm 200..2000] [leg_ms 2000..120000]\r\n");
    shellPrint(shell,
               "       control shape star [diam_mm 300..1600] [leg_ms 2000..120000]  (五角星, 起点=左下顶点)\r\n");
    shellPrint(shell,
               "       control shape heart [width_mm 300..1600] [leg_ms 2000..120000] (起点=下尖)\r\n");
    shellPrint(shell,
               "       control shape heart_vel [width_mm 300..1600] [speed_mm_s 50..900] (速度曲线)\r\n");
    shellPrint(shell,
               "       control shape status | stop; 起点=当前位姿, +x=当前前方, +y=当前左方\r\n");
    shellPrint(shell,
               "       defaults: rect 1000x600, star/heart 800, heart_vel 800/300; leg_ms=30000\r\n");
    shellPrint(shell,
               "       continuous: 段间 20mm 内切下一目标, 不重新预检/停车; 最后一段 TARGET 停车\r\n");
}

static int ShellControl_ShapeStart(Shell *shell, Board_Shape_t shape, const char *name,
                                   long a_mm, long b_mm, long leg_ms)
{
    int rc = Board_ControlTest_StartShape(shape, (float)a_mm / 1000.0f,
                                          (float)b_mm / 1000.0f, (uint32_t)leg_ms);

    if (rc == 0)
    {
        shellPrint(shell,
                   "control shape: STARTED %s a=%ldmm b=%ldmm leg_timeout=%ldms\r\n",
                   name, a_mm, b_mm, leg_ms);
        shellPrint(shell,
                   "control shape: poll 'control shape status' (or 'control test status'); stop with 'control shape stop'\r\n");
        return 0;
    }
    if (rc == -1)
    {
        shellPrint(shell, "control shape: already running or control active\r\n");
    }
    else if (rc == -2)
    {
        shellPrint(shell, "control shape: EKF disabled; run 'ekf start'\r\n");
    }
    else if (rc == -3)
    {
        shellPrint(shell, "control shape: task create failed (heap?)\r\n");
    }
    else
    {
        shellPrint(shell, "control shape: bad argument/range\r\n");
    }
    return -1;
}

static int ShellControl_HeartVelStart(Shell *shell, long width_mm, long speed_mm_s)
{
    int rc = Board_ControlTest_StartHeartVelocity((float)width_mm / 1000.0f,
                                                  (float)speed_mm_s / 1000.0f);

    if (rc == 0)
    {
        shellPrint(shell,
                   "control shape: STARTED heart_vel width=%ldmm speed=%ldmm/s\r\n",
                   width_mm, speed_mm_s);
        shellPrint(shell,
                   "control shape: poll 'control shape status' (or 'control test status'); stop with 'control shape stop'\r\n");
        return 0;
    }
    if (rc == -1)
    {
        shellPrint(shell, "control shape: already running or control active\r\n");
    }
    else if (rc == -2)
    {
        shellPrint(shell, "control shape: EKF disabled; run 'ekf start'\r\n");
    }
    else if (rc == -3)
    {
        shellPrint(shell, "control shape: task create failed (heap?)\r\n");
    }
    else
    {
        shellPrint(shell, "control shape: bad argument/range\r\n");
    }
    return -1;
}

static void ShellControl_Status(Shell *shell)
{
    Board_Control_Status_t s;

    if (Board_Control_GetStatus(&s) == 0U)
    {
        shellPrint(shell, "control: not initialized\r\n");
        return;
    }
    shellPrint(shell, "control: active=%u mode=%s ctrl=%s reason=%s elapsed=%lums timeout=%lums\r\n",
               (unsigned)s.active, ShellControl_ModeName(s.mode),
               (s.controller != 0U) ? "PD+FF" : "LQR",
               ShellControl_ReasonName(s.reason),
               (unsigned long)s.elapsed_ms, (unsigned long)s.timeout_ms);
    shellPrint(shell, "target: x=%ldmm y=%ldmm yaw=%lddeg\r\n",
               (long)(s.x_ref * 1000.0f), (long)(s.y_ref * 1000.0f),
               (long)(s.yaw_ref * 57.29578f));
    shellPrint(shell, "pose:   x=%ldmm y=%ldmm yaw=%lddeg  v=%ld,%ldmm/s w=%ldmrad/s\r\n",
               (long)(s.x * 1000.0f), (long)(s.y * 1000.0f),
               (long)(s.yaw * 57.29578f),
               (long)(s.vx * 1000.0f), (long)(s.vy * 1000.0f),
               (long)(s.omega * 1000.0f));
    shellPrint(shell, "error:  ex=%ldmm ey=%ldmm eyaw=%lddeg\r\n",
               (long)(s.ex * 1000.0f), (long)(s.ey * 1000.0f),
               (long)(s.eyaw * 57.29578f));
    shellPrint(shell, "cmd:    vx=%ldmm/s vy=%ldmm/s w=%ldmrad/s\r\n",
               (long)(s.vx_cmd * 1000.0f), (long)(s.vy_cmd * 1000.0f),
               (long)(s.omega_cmd * 1000.0f));
    shellPrint(shell, "ctrl:   loop=%ums max=%ums omega_filt=%ldmrad/s\r\n",
               (unsigned)s.loop_ms, (unsigned)s.loop_max_ms,
               (long)(s.omega_filt * 1000.0f));
    shellPrint(shell, "sway:   max|lat|=%ldmm max|eyaw|=%lddeg max|omega|=%ldmrad/s\r\n",
               (long)(s.max_lat_err * 1000.0f),
               (long)(s.max_yaw_err * 57.29578f),
               (long)(s.max_omega * 1000.0f));
}

static void ShellControl_Trace(Shell *shell)
{
    Board_Control_Trace_t rows[BOARD_CONTROL_TRACE_DEPTH];
    uint32_t count;
    uint32_t i;

    // 串口输出占用 Shell，运行时要能立即处理 stop。
    if (Board_Control_IsActive() || Board_ControlTest_IsActive())
    {
        shellPrint(shell, "control trace: wait until stopped\r\n");
        return;
    }
    count = Board_Control_GetTrace(rows, BOARD_CONTROL_TRACE_DEPTH);
    shellPrint(shell, "control trace: %lu checks, mask bits 0..3=FL1,FR2,RL4,RR3\r\n",
               (unsigned long)count);
    shellPrint(shell, "t_ms stage read en valid wheel fresh qfail updates missed age_ms lost_ms reject\r\n");
    for (i = 0U; i < count; i++)
    {
        const Board_Control_Trace_t *r = &rows[i];
        const char *stage = (r->stage == BOARD_CONTROL_CHECK_RUN) ? "RUN" :
                            (r->stage == BOARD_CONTROL_CHECK_START) ? "START" : "PREFLIGHT";
        shellPrint(shell, "%lu %s %u %u %u %u %02X %02X %lu %lu %lu %lu %u\r\n",
                   (unsigned long)r->tick_ms, stage, (unsigned)r->read_ok,
                   (unsigned)r->enabled, (unsigned)r->valid, (unsigned)r->wheel_ok,
                   (unsigned)r->pos_fresh_mask, (unsigned)r->pos_query_fail_mask,
                   (unsigned long)r->updates, (unsigned long)r->missed,
                   (unsigned long)r->age_ms, (unsigned long)r->lost_ms,
                   (unsigned)r->rejected);
    }
}

static void ShellControl_TestStatus(Shell *shell)
{
    Board_ControlTest_Result_t r;
    uint8_t i;

    if (Board_ControlTest_GetResult(&r) == 0U)
    {
        shellPrint(shell, "control test: no result\r\n");
        return;
    }
    {
        uint8_t legs_total = (r.legs_total != 0U) ? r.legs_total : 4U;

        shellPrint(shell,
                   "test: active=%u done=%u failed=%u loop=%u/%u leg=%u/%u legs=%u elapsed=%lums\r\n",
                   (unsigned)r.active, (unsigned)r.done, (unsigned)r.failed,
                   (unsigned)r.loops_done, (unsigned)r.loops_total,
                   (unsigned)(r.leg + 1U), (unsigned)legs_total,
                   (unsigned)r.legs_done, (unsigned long)r.elapsed_ms);
    }
    shellPrint(shell, "config: shape=%s a=%ldmm b=%ldmm leg_timeout=%lums speed=%umm/s\r\n",
               ShellControl_ShapeName(r.shape),
               (long)(r.size_a_m * 1000.0f), (long)(r.size_b_m * 1000.0f),
               (unsigned long)r.leg_timeout_ms, (unsigned)r.speed_mm_s);
    shellPrint(shell, "start: x=%ldmm y=%ldmm yaw=%lddeg\r\n",
               (long)(r.start_x * 1000.0f), (long)(r.start_y * 1000.0f),
               (long)(r.start_yaw * 57.29578f));
    shellPrint(shell, "end:   x=%ldmm y=%ldmm yaw=%lddeg\r\n",
               (long)(r.end_x * 1000.0f), (long)(r.end_y * 1000.0f),
               (long)(r.end_yaw * 57.29578f));
    shellPrint(shell, "closure=%ldmm yaw_drift=%lddeg max_leg_err=%ldmm max_leg_yaw=%lddeg\r\n",
               (long)(r.closure_m * 1000.0f), (long)(r.yaw_drift_rad * 57.29578f),
               (long)(r.max_leg_err_m * 1000.0f),
               (long)(r.max_leg_yaw_rad * 57.29578f));
    shellPrint(shell,
               "vbus_rest=[%u,%u,%u,%u]mV vbus_min=[%u,%u,%u,%u]mV\r\n",
               (unsigned)r.vbus_rest_mv[0], (unsigned)r.vbus_rest_mv[1],
               (unsigned)r.vbus_rest_mv[2], (unsigned)r.vbus_rest_mv[3],
               (unsigned)r.vbus_min_mv[0], (unsigned)r.vbus_min_mv[1],
               (unsigned)r.vbus_min_mv[2], (unsigned)r.vbus_min_mv[3]);
    shellPrint(shell,
               "drop=[%u,%u,%u,%u]mV curr_max=[%u,%u,%u,%u]mA (FL,FR,RL,RR)\r\n",
               (unsigned)((r.vbus_rest_mv[0] > r.vbus_min_mv[0])
                              ? (r.vbus_rest_mv[0] - r.vbus_min_mv[0])
                              : 0U),
               (unsigned)((r.vbus_rest_mv[1] > r.vbus_min_mv[1])
                              ? (r.vbus_rest_mv[1] - r.vbus_min_mv[1])
                              : 0U),
               (unsigned)((r.vbus_rest_mv[2] > r.vbus_min_mv[2])
                              ? (r.vbus_rest_mv[2] - r.vbus_min_mv[2])
                              : 0U),
               (unsigned)((r.vbus_rest_mv[3] > r.vbus_min_mv[3])
                              ? (r.vbus_rest_mv[3] - r.vbus_min_mv[3])
                              : 0U),
               (unsigned)r.curr_max_ma[0], (unsigned)r.curr_max_ma[1],
               (unsigned)r.curr_max_ma[2], (unsigned)r.curr_max_ma[3]);
    if (r.loops_done > 0U)
    {
        shellPrint(shell, "loop closures:");
        for (i = 0U; (i < r.loops_done) && (i < BOARD_CONTROL_TEST_MAX_LOOPS); i++)
        {
            shellPrint(shell, " %u:%ldmm/%lddeg", (unsigned)(i + 1U),
                       (long)(r.loop_closure_m[i] * 1000.0f),
                       (long)(r.loop_yaw_rad[i] * 57.29578f));
        }
        shellPrint(shell, "\r\n");
    }
    if (r.failed != 0U)
    {
        static const char *const phases[] = {"POSE", "START", "RUN", "CLOSURE"};
        shellPrint(shell, "fail: loop=%u phase=%s ", (unsigned)(r.fail_loop + 1U),
                   phases[r.phase]);
        if ((r.phase == BOARD_TEST_START) || (r.phase == BOARD_TEST_RUN))
        {
            shellPrint(shell, "leg=%u start_rc=%d ", (unsigned)(r.fail_leg + 1U),
                       (int)r.start_rc);
        }
        if (r.fail_reason >= 0)
        {
            shellPrint(shell, "reason=%s\r\n", ShellControl_ReasonName((uint8_t)r.fail_reason));
        }
        else
        {
            shellPrint(shell, "code=%d\r\n", (int)r.fail_reason);
        }
    }
}

static int ShellControl_TestStart(Shell *shell, long loops, long dist_mm, long timeout)
{
    int rc;

    if ((loops < 1) || (loops > (long)BOARD_CONTROL_TEST_MAX_LOOPS) ||
        (dist_mm < 100) || (dist_mm > 2000) ||
        (timeout < 2000) || (timeout > 120000))
    {
        shellPrint(shell,
                   "usage: control test [loops 1..10] [dist_mm 100..2000] [leg_ms 2000..120000]\r\n");
        return -1;
    }
    rc = Board_ControlTest_Start((uint16_t)loops, (float)dist_mm / 1000.0f,
                                 (uint32_t)timeout);
    if (rc == 0)
    {
        shellPrint(shell,
                   "control test: STARTED loops=%ld dist=%ldmm leg_timeout=%ldms\r\n",
                   loops, dist_mm, timeout);
        shellPrint(shell, "control test: poll 'control test status'; stop with 'control test stop'\r\n");
        return 0;
    }
    if (rc == -1)
    {
        shellPrint(shell, "control test: already running or control active\r\n");
    }
    else if (rc == -2)
    {
        shellPrint(shell, "control test: EKF disabled; run 'ekf start'\r\n");
    }
    else if (rc == -3)
    {
        shellPrint(shell, "control test: task create failed (heap?)\r\n");
    }
    else
    {
        shellPrint(shell, "control test: bad argument\r\n");
    }
    return -1;
}

static int Shell_CmdControl(int argc, char **argv)
{
    Shell *shell = Board_Shell_Get();
    const char *verb;
    long a;
    long b;
    long timeout;
    int rc;

    if (argc < 2)
    {
        shellPrint(shell,
                   "control status | trace | stop | hold [ms] | move <dx_mm> <dy_mm> [ms] | "
                   "vel <vx_mm_s> <vy_mm_s> [ms]\r\n");
        shellPrint(shell,
                   "control test [loops] [dist_mm] [leg_ms] | test status|stop\r\n");
        shellPrint(shell,
                   "control shape rect|star|heart ... | shape status|stop\r\n");
        return 0;
    }
    verb = argv[1];

    if (strcmp(verb, "status") == 0)
    {
        ShellControl_Status(shell);
        return 0;
    }
    if (strcmp(verb, "trace") == 0)
    {
        ShellControl_Trace(shell);
        return 0;
    }
    if (strcmp(verb, "stop") == 0)
    {
        Board_ControlTest_Stop();
        shellPrint(shell, "control: STOP sent; motors disabled\r\n");
        return 0;
    }
    if (strcmp(verb, "hold") == 0)
    {
        timeout = 0;
        if ((argc >= 3) && (ShellControl_ParseLong(argv[2], &timeout) != 0))
        {
            shellPrint(shell, "control hold: bad timeout\r\n");
            return -1;
        }
        if ((timeout < 0) || (timeout > 600000))
        {
            shellPrint(shell, "control hold: ms 0..600000 (0=infinite)\r\n");
            return -1;
        }
        rc = Board_Control_Hold((uint32_t)timeout);
        if (rc != BOARD_CONTROL_OK)
        {
            return ShellControl_Report(shell, rc);
        }
        shellPrint(shell, "control: HOLD started (yaw held, timeout=%ldms)\r\n", timeout);
        return 0;
    }
    if (strcmp(verb, "move") == 0)
    {
        if ((argc < 4) ||
            (ShellControl_ParseLong(argv[2], &a) != 0) ||
            (ShellControl_ParseLong(argv[3], &b) != 0))
        {
            shellPrint(shell, "usage: control move <dx_mm> <dy_mm> [ms]\r\n");
            return -1;
        }
        timeout = SHELL_CONTROL_DEFAULT_MOVE_MS;
        if ((argc >= 5) && (ShellControl_ParseLong(argv[4], &timeout) != 0))
        {
            shellPrint(shell, "control move: bad timeout\r\n");
            return -1;
        }
        if ((a < -3000) || (a > 3000) || (b < -3000) || (b > 3000) ||
            (timeout < 100) || (timeout > 120000))
        {
            shellPrint(shell, "control move: dx/dy -3000..3000mm, ms 100..120000\r\n");
            return -1;
        }
        rc = Board_Control_StartMove((float)a / 1000.0f, (float)b / 1000.0f,
                                     (uint32_t)timeout);
        if (rc != BOARD_CONTROL_OK)
        {
            return ShellControl_Report(shell, rc);
        }
        shellPrint(shell, "control: MOVE started dx=%ldmm dy=%ldmm timeout=%ldms\r\n",
                   a, b, timeout);
        return 0;
    }
    if (strcmp(verb, "mode") == 0)
    {
        if (argc == 2)
        {
            shellPrint(shell, "control: controller=%s\r\n",
                       (Board_Control_GetController() != 0U) ? "PD+FF" : "LQR");
            return 0;
        }
        if (strcmp(argv[2], "pd") == 0)
        {
            Board_Control_SetController(1U);
            shellPrint(shell, "control: controller=PD+FF (yaw PD + 位置P/速度反馈)\r\n");
            return 0;
        }
        if (strcmp(argv[2], "lqr") == 0)
        {
            Board_Control_SetController(0U);
            shellPrint(shell, "control: controller=LQR\r\n");
            return 0;
        }
        shellPrint(shell, "usage: control mode [pd|lqr]\r\n");
        return -1;
    }
    if (strcmp(verb, "test") == 0)
    {
        long loops = 5;
        long dist_mm = 1000;
        // 1m 段在 0.5m/s + 到位稳定下可能超过 30s；默认给 60s，避免正常段被误 timeout。
        long leg_ms = 60000;

        if ((argc >= 3) && (strcmp(argv[2], "status") == 0))
        {
            ShellControl_TestStatus(shell);
            return 0;
        }
        if ((argc >= 3) && (strcmp(argv[2], "stop") == 0))
        {
            Board_ControlTest_Stop();
            shellPrint(shell, "control test: STOP requested\r\n");
            return 0;
        }
        if ((argc >= 3) && (ShellControl_ParseLong(argv[2], &loops) != 0))
        {
            shellPrint(shell, "control test: bad loops\r\n");
            return -1;
        }
        if ((argc >= 4) && (ShellControl_ParseLong(argv[3], &dist_mm) != 0))
        {
            shellPrint(shell, "control test: bad dist_mm\r\n");
            return -1;
        }
        if ((argc >= 5) && (ShellControl_ParseLong(argv[4], &leg_ms) != 0))
        {
            shellPrint(shell, "control test: bad leg_ms\r\n");
            return -1;
        }
        return ShellControl_TestStart(shell, loops, dist_mm, leg_ms);
    }
    if (strcmp(verb, "shape") == 0)
    {
        const char *shape_name;
        long a;
        long b;
        long timeout;

        if (argc < 3)
        {
            ShellControl_ShapeHelp(shell);
            return 0;
        }
        shape_name = argv[2];
        if (strcmp(shape_name, "status") == 0)
        {
            ShellControl_TestStatus(shell);
            return 0;
        }
        if (strcmp(shape_name, "stop") == 0)
        {
            Board_ControlTest_Stop();
            shellPrint(shell, "control shape: STOP requested\r\n");
            return 0;
        }
        if (strcmp(shape_name, "rect") == 0)
        {
            a = 1000;
            b = 600;
            timeout = 30000;
            if (((argc >= 4) && (ShellControl_ParseLong(argv[3], &a) != 0)) ||
                ((argc >= 5) && (ShellControl_ParseLong(argv[4], &b) != 0)) ||
                ((argc >= 6) && (ShellControl_ParseLong(argv[5], &timeout) != 0)))
            {
                shellPrint(shell, "control shape rect: bad argument\r\n");
                ShellControl_ShapeHelp(shell);
                return -1;
            }
            if ((a < 200) || (a > 2000) || (b < 200) || (b > 2000) ||
                (timeout < 2000) || (timeout > 120000))
            {
                ShellControl_ShapeHelp(shell);
                return -1;
            }
            return ShellControl_ShapeStart(shell, BOARD_SHAPE_RECT, "rect", a, b, timeout);
        }
        if (strcmp(shape_name, "heart_vel") == 0)
        {
            long speed = 300;

            a = 800;
            if (((argc >= 4) && (ShellControl_ParseLong(argv[3], &a) != 0)) ||
                ((argc >= 5) && (ShellControl_ParseLong(argv[4], &speed) != 0)))
            {
                shellPrint(shell, "control shape heart_vel: bad argument\r\n");
                ShellControl_ShapeHelp(shell);
                return -1;
            }
            if ((a < 300) || (a > 1600) || (speed < 50) || (speed > 900))
            {
                ShellControl_ShapeHelp(shell);
                return -1;
            }
            return ShellControl_HeartVelStart(shell, a, speed);
        }
        if ((strcmp(shape_name, "star") == 0) || (strcmp(shape_name, "heart") == 0))
        {
            Board_Shape_t shape;

            a = 800;
            timeout = 30000;
            if (((argc >= 4) && (ShellControl_ParseLong(argv[3], &a) != 0)) ||
                ((argc >= 5) && (ShellControl_ParseLong(argv[4], &timeout) != 0)))
            {
                shellPrint(shell, "control shape %s: bad argument\r\n", shape_name);
                ShellControl_ShapeHelp(shell);
                return -1;
            }
            if ((a < 300) || (a > 1600) || (timeout < 2000) || (timeout > 120000))
            {
                ShellControl_ShapeHelp(shell);
                return -1;
            }
            shape = (strcmp(shape_name, "star") == 0) ? BOARD_SHAPE_STAR : BOARD_SHAPE_HEART;
            return ShellControl_ShapeStart(shell, shape, shape_name, a, 0, timeout);
        }
        ShellControl_ShapeHelp(shell);
        return -1;
    }
    if (strcmp(verb, "vel") == 0)
    {
        if ((argc < 4) ||
            (ShellControl_ParseLong(argv[2], &a) != 0) ||
            (ShellControl_ParseLong(argv[3], &b) != 0))
        {
            shellPrint(shell, "usage: control vel <vx_mm_s> <vy_mm_s> [ms]\r\n");
            return -1;
        }
        timeout = SHELL_CONTROL_DEFAULT_VEL_MS;
        if ((argc >= 5) && (ShellControl_ParseLong(argv[4], &timeout) != 0))
        {
            shellPrint(shell, "control vel: bad timeout\r\n");
            return -1;
        }
        if ((a < -400) || (a > 400) || (b < -400) || (b > 400) ||
            (timeout < 100) || (timeout > 60000))
        {
            shellPrint(shell, "control vel: vx/vy -400..400mm/s, ms 100..60000\r\n");
            return -1;
        }
        rc = Board_Control_StartVelocity((float)a / 1000.0f, (float)b / 1000.0f,
                                         (uint32_t)timeout);
        if (rc != BOARD_CONTROL_OK)
        {
            return ShellControl_Report(shell, rc);
        }
        shellPrint(shell, "control: VEL started vx=%ldmm/s vy=%ldmm/s timeout=%ldms\r\n",
                   a, b, timeout);
        return 0;
    }

    shellPrint(shell,
               "control status | trace | stop | hold [ms] | move <dx_mm> <dy_mm> [ms] | "
               "vel <vx_mm_s> <vy_mm_s> [ms]\r\n");
    shellPrint(shell,
               "control test [loops] [dist_mm] [leg_ms] | test status|stop\r\n");
    shellPrint(shell,
               "control shape rect|star|heart ... | shape status|stop\r\n");
    return -1;
}

SHELL_EXPORT_CMD(
    SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
    control, Shell_CmdControl, PD+FF/LQR: status/trace/stop/hold/move/vel/test/shape);

// ---------------------------------------------------------------------------
// yaw 环独立调参命令（2027-01-01）
//   yaw status
//   yaw pid <kp> <kd> [ki]
//   yaw dyn <slew_rad_s> <lpf 0..1>
//   yaw db <deg> <omega_rad_s>
//   yaw hold [target_deg] [timeout_ms]   // 绝对角度；省略=保持当前 yaw
//   yaw step <delta_deg> [timeout_ms]    // 相对当前 yaw 转动
//   yaw stop | reset
// ---------------------------------------------------------------------------
static int ShellYaw_ParseFloat(const char *text, float *value)
{
    char *end = NULL;
    float parsed;

    if ((text == NULL) || (*text == '\0') || (value == NULL))
    {
        return -1;
    }
    parsed = strtof(text, &end);
    if ((end == text) || (*end != '\0') || !isfinite(parsed))
    {
        return -1;
    }
    *value = parsed;
    return 0;
}

static void ShellYaw_Print(Shell *shell)
{
    Board_Control_YawPid_t p;

    Board_Control_GetYawPid(&p);
    shellPrint(shell,
               "yaw: kp=%ld/100 kd=%ld/100 ki=%ld/100 slew=%ld/1000 lpf=%ld/100 "
               "db=%ld/10deg dbw=%ld/1000\r\n",
               (long)lroundf(p.kp * 100.0f), (long)lroundf(p.kd * 100.0f),
               (long)lroundf(p.ki * 100.0f), (long)lroundf(p.slew * 1000.0f),
               (long)lroundf(p.lpf * 100.0f), (long)lroundf(p.db_deg * 10.0f),
               (long)lroundf(p.db_omega * 1000.0f));
    shellPrint(shell,
               "yaw: status | pid <kp> <kd> [ki] | dyn <slew> <lpf> | db <deg> <omega> | "
               "hold [deg] [ms] | step <delta_deg> [ms] | stop | reset\r\n");
    shellPrint(shell, "yaw: hold/step 持续闭环不自动停；ms=0 无限（默认），yaw stop 停止\r\n");
}

static int Shell_CmdYaw(int argc, char **argv)
{
    Shell *shell = Board_Shell_Get();
    const char *verb = (argc >= 2) ? argv[1] : "status";

    if ((strcmp(verb, "status") == 0) || (strcmp(verb, "help") == 0))
    {
        ShellYaw_Print(shell);
        ShellControl_Status(shell);
        return 0;
    }
    if (strcmp(verb, "stop") == 0)
    {
        Board_ControlTest_Stop();
        shellPrint(shell, "yaw: STOP sent; motors disabled\r\n");
        return 0;
    }
    if (strcmp(verb, "reset") == 0)
    {
        Board_Control_ResetYawPid();
        ShellYaw_Print(shell);
        return 0;
    }
    if (strcmp(verb, "pid") == 0)
    {
        float kp;
        float kd;
        float ki = 0.0f;

        if ((argc < 4) || (ShellYaw_ParseFloat(argv[2], &kp) != 0) ||
            (ShellYaw_ParseFloat(argv[3], &kd) != 0) ||
            ((argc >= 5) && (ShellYaw_ParseFloat(argv[4], &ki) != 0)))
        {
            shellPrint(shell, "usage: yaw pid <kp> <kd> [ki]\r\n");
            return -1;
        }
        if (Board_Control_SetYawPid(kp, kd, ki) != BOARD_CONTROL_OK)
        {
            shellPrint(shell, "yaw pid: range kp 0..50, kd 0..20, ki 0..20\r\n");
            return -1;
        }
        ShellYaw_Print(shell);
        return 0;
    }
    if (strcmp(verb, "dyn") == 0)
    {
        float slew;
        float lpf;

        if ((argc < 4) || (ShellYaw_ParseFloat(argv[2], &slew) != 0) ||
            (ShellYaw_ParseFloat(argv[3], &lpf) != 0))
        {
            shellPrint(shell, "usage: yaw dyn <slew_rad_s> <lpf 0..1>\r\n");
            return -1;
        }
        if (Board_Control_SetYawDynamics(slew, lpf) != BOARD_CONTROL_OK)
        {
            shellPrint(shell, "yaw dyn: range slew 0.005..2.0, lpf 0.01..1.0\r\n");
            return -1;
        }
        ShellYaw_Print(shell);
        return 0;
    }
    if (strcmp(verb, "db") == 0)
    {
        float deg;
        float omega;

        if ((argc < 4) || (ShellYaw_ParseFloat(argv[2], &deg) != 0) ||
            (ShellYaw_ParseFloat(argv[3], &omega) != 0))
        {
            shellPrint(shell, "usage: yaw db <deg> <omega_rad_s>\r\n");
            return -1;
        }
        if (Board_Control_SetYawDeadband(deg, omega) != BOARD_CONTROL_OK)
        {
            shellPrint(shell, "yaw db: range deg 0..5, omega 0..0.5\r\n");
            return -1;
        }
        ShellYaw_Print(shell);
        return 0;
    }
    if (strcmp(verb, "hold") == 0)
    {
        Board_Localization_Snapshot_t loc;
        float target;
        long timeout = 0;

        if (Board_Localization_GetSnapshot(&loc) == 0U)
        {
            shellPrint(shell, "yaw hold: EKF snapshot unavailable\r\n");
            return -1;
        }
        target = loc.yaw;
        if ((argc >= 3) && (ShellYaw_ParseFloat(argv[2], &target) != 0))
        {
            shellPrint(shell, "usage: yaw hold [target_deg] [timeout_ms; 0=infinite]\r\n");
            return -1;
        }
        if ((argc >= 4) && (ShellControl_ParseLong(argv[3], &timeout) != 0))
        {
            shellPrint(shell, "yaw hold: bad timeout\r\n");
            return -1;
        }
        if ((timeout < 0) || ((timeout != 0) && (timeout < 100)) ||
            (timeout > 60000))
        {
            shellPrint(shell, "yaw hold: ms 0(infinite) or 100..60000\r\n");
            return -1;
        }
        if (Board_Control_StartYaw(target * (float)(3.14159265358979323846 / 180.0),
                                   (uint32_t)timeout) != BOARD_CONTROL_OK)
        {
            shellPrint(shell, "yaw hold: start failed (EKF/bus?)\r\n");
            return -1;
        }
        if (timeout == 0)
        {
            shellPrint(shell, "yaw: HOLD started target=%ld/10deg timeout=0(infinite); stop with 'yaw stop'\r\n",
                       (long)lroundf(target * 10.0f));
        }
        else
        {
            shellPrint(shell, "yaw: HOLD started target=%ld/10deg timeout=%ldms\r\n",
                       (long)lroundf(target * 10.0f), timeout);
        }
        return 0;
    }
    if (strcmp(verb, "step") == 0)
    {
        Board_Localization_Snapshot_t loc;
        float delta;
        float target;
        long timeout = 0;

        if ((argc < 3) || (ShellYaw_ParseFloat(argv[2], &delta) != 0))
        {
            shellPrint(shell, "usage: yaw step <delta_deg> [timeout_ms; 0=infinite]\r\n");
            return -1;
        }
        if ((argc >= 4) && (ShellControl_ParseLong(argv[3], &timeout) != 0))
        {
            shellPrint(shell, "yaw step: bad timeout\r\n");
            return -1;
        }
        if ((timeout < 0) || ((timeout != 0) && (timeout < 100)) ||
            (timeout > 60000) || (fabsf(delta) > 180.0f))
        {
            shellPrint(shell, "yaw step: |delta|<=180deg, ms 0(infinite) or 100..60000\r\n");
            return -1;
        }
        if (Board_Localization_GetSnapshot(&loc) == 0U)
        {
            shellPrint(shell, "yaw step: EKF snapshot unavailable\r\n");
            return -1;
        }
        target = loc.yaw + delta * (float)(3.14159265358979323846 / 180.0);
        if (Board_Control_StartYaw(target, (uint32_t)timeout) != BOARD_CONTROL_OK)
        {
            shellPrint(shell, "yaw step: start failed (EKF/bus?)\r\n");
            return -1;
        }
        if (timeout == 0)
        {
            shellPrint(shell, "yaw: STEP started delta=%ld/10deg target=%ld/10deg timeout=0(infinite); stop with 'yaw stop'\r\n",
                       (long)lroundf(delta * 10.0f),
                       (long)lroundf(target * (float)(1800.0 / 3.14159265358979323846)));
        }
        else
        {
            shellPrint(shell, "yaw: STEP started delta=%ld/10deg target=%ld/10deg timeout=%ldms\r\n",
                       (long)lroundf(delta * 10.0f),
                       (long)lroundf(target * (float)(1800.0 / 3.14159265358979323846)),
                       timeout);
        }
        return 0;
    }

    ShellYaw_Print(shell);
    return -1;
}

SHELL_EXPORT_CMD(
    SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
    yaw, Shell_CmdYaw, yaw loop: status/pid/dyn/db/hold/step/stop/reset);
