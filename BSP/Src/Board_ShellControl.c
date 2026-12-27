// LQR 直行/横行控制台命令。只做命令解析和状态显示；控制循环在 Board_Control.c。
#include "Board_Shell.h"
#include "Board_Control.h"
#include "shell.h"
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
        case BOARD_CONTROL_REASON_NONE:
        default:
            return "NONE";
    }
}

static void ShellControl_Status(Shell *shell)
{
    Board_Control_Status_t s;

    if (Board_Control_GetStatus(&s) == 0U)
    {
        shellPrint(shell, "control: not initialized\r\n");
        return;
    }
    shellPrint(shell, "control: active=%u mode=%s reason=%s elapsed=%lums timeout=%lums\r\n",
               (unsigned)s.active, ShellControl_ModeName(s.mode),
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
                   "control status | stop | hold [ms] | move <dx_mm> <dy_mm> [ms] | "
                   "vel <vx_mm_s> <vy_mm_s> [ms]\r\n");
        return 0;
    }
    verb = argv[1];

    if (strcmp(verb, "status") == 0)
    {
        ShellControl_Status(shell);
        return 0;
    }
    if (strcmp(verb, "stop") == 0)
    {
        Board_Control_Stop();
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
            (timeout < 100) || (timeout > 60000))
        {
            shellPrint(shell, "control move: dx/dy -3000..3000mm, ms 100..60000\r\n");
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
               "control status | stop | hold [ms] | move <dx_mm> <dy_mm> [ms] | "
               "vel <vx_mm_s> <vy_mm_s> [ms]\r\n");
    return -1;
}

SHELL_EXPORT_CMD(
    SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
    control, Shell_CmdControl, LQR straight/lateral: status/stop/hold/move/vel);
