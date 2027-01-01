// EKF / 里程计台架查看命令：ekf status | reset | start | stop。
// 正式控制直接读 Board_Localization_GetSnapshot()，不要解析 Shell 文本。
#include "Board_Shell.h"
#include "Board_Localization.h"
#include "shell.h"
#include "main.h"
#include <string.h>

static void Shell_EkfPrintFixed(Shell *shell, float value)
{
    int32_t milli = (int32_t)(value * 1000.0f);
    int32_t abs_milli = (milli < 0) ? -milli : milli;

    shellPrint(shell, "%s%ld.%03ld", (milli < 0) ? "-" : "",
               (long)(abs_milli / 1000), (long)(abs_milli % 1000));
}

static void Shell_EkfPrintMilli(Shell *shell, const char *name, float value)
{
    shellPrint(shell, "%s=", name);
    Shell_EkfPrintFixed(shell, value);
    shellPrint(shell, " ");
}

static void Shell_EkfPrintDeg(Shell *shell, const char *name, float rad)
{
    int32_t milli = (int32_t)(rad * (180000.0f / 3.14159265358979323846f));
    int32_t abs_milli = (milli < 0) ? -milli : milli;

    shellPrint(shell, "%s=%s%ld.%03lddeg ", name, (milli < 0) ? "-" : "",
               (long)(abs_milli / 1000), (long)(abs_milli % 1000));
}

static void Shell_EkfPrintStatus(Shell *shell)
{
    Board_Localization_Snapshot_t s;

    if (!Board_Localization_GetSnapshot(&s))
    {
        shellPrint(shell, "ekf: snapshot unavailable\r\n");
        return;
    }
    shellPrint(shell,
               "ekf: enabled=%u valid=%u updates=%lu missed=%lu dt=",
               (unsigned)s.enabled, (unsigned)s.valid,
               (unsigned long)s.updates, (unsigned long)s.missed);
    Shell_EkfPrintFixed(shell, s.dt * 1000.0f);
    shellPrint(shell, "ms\r\n");
    shellPrint(shell, "pose: ");
    Shell_EkfPrintMilli(shell, "x", s.x);
    Shell_EkfPrintMilli(shell, "y", s.y);
    Shell_EkfPrintDeg(shell, "yaw", s.yaw);
    shellPrint(shell, "\r\nvel:  ");
    Shell_EkfPrintMilli(shell, "vx", s.vx);
    Shell_EkfPrintMilli(shell, "vy", s.vy);
    Shell_EkfPrintMilli(shell, "w", s.omega);
    shellPrint(shell, "\r\nodom: ");
    Shell_EkfPrintMilli(shell, "x", s.odom_x);
    Shell_EkfPrintMilli(shell, "y", s.odom_y);
    Shell_EkfPrintDeg(shell, "yaw", s.odom_yaw);
    shellPrint(shell, "\r\ngyro: ");
    Shell_EkfPrintDeg(shell, "yaw", s.gyro_yaw);
    Shell_EkfPrintMilli(shell, "w", s.gyro_omega);
    shellPrint(shell, "ok=%u age=%lums\r\n", (unsigned)s.gyro_ok,
               (unsigned long)s.gyro_age_ms);
    shellPrint(shell, "pos mask: fresh=%02X query_fail=%02X (bits 0..3=FL,FR,RL,RR)\r\n",
               (unsigned)s.pos_fresh_mask, (unsigned)s.pos_query_fail_mask);
    shellPrint(shell, "flow: ok=%u used=%u age=%ums frames=%lu\r\n",
               (unsigned)s.flow_ok, (unsigned)s.flow_used,
               (unsigned)s.flow_age_ms, (unsigned long)s.flow_frames);
    shellPrint(shell,
               "flow calc: frames=%lu skipped=%lu time=%lums sum_fwd=%ldmm sum_left=%ldmm\r\n",
               (unsigned long)s.flow_proc_frames,
               (unsigned long)s.flow_skipped_frames,
               (unsigned long)(s.flow_proc_time_us / 1000U),
               (long)(s.flow_sum_fwd_m * 1000.0f),
               (long)(s.flow_sum_left_m * 1000.0f));
    shellPrint(shell, "wheel: ok=%u mps=[", (unsigned)s.wheel_ok);
    {
        uint32_t i;
        for (i = 0U; i < 4U; i++)
        {
            Shell_EkfPrintFixed(shell, s.wheel_mps[i]);
            if (i < 3U)
            {
                shellPrint(shell, ",");
            }
        }
    }
    shellPrint(shell, "] curr=[%u,%u,%u,%u]mA extrap=%u/%ums\r\n",
               (unsigned)s.current_ma[0], (unsigned)s.current_ma[1],
               (unsigned)s.current_ma[2], (unsigned)s.current_ma[3],
               (unsigned)s.extrapolated, (unsigned)s.extrap_ms);
    shellPrint(shell, "pos=[%ld,%ld,%ld,%ld] counts\r\n",
               (long)s.wheel_pos[0], (long)s.wheel_pos[1],
               (long)s.wheel_pos[2], (long)s.wheel_pos[3]);
}

static int Shell_CmdEkf(int argc, char **argv)
{
    Shell *shell = Board_Shell_Get();

    if (argc < 2)
    {
        shellPrint(shell, "ekf status | reset | start | stop\r\n");
        return 0;
    }
    if (strcmp(argv[1], "status") == 0)
    {
        Shell_EkfPrintStatus(shell);
        return 0;
    }
    if (strcmp(argv[1], "reset") == 0)
    {
        Board_Localization_RequestReset();
        shellPrint(shell, "ekf: reset requested\r\n");
        return 0;
    }
    if (strcmp(argv[1], "start") == 0)
    {
        Board_Localization_SetEnabled(1U);
        shellPrint(shell, "ekf: started\r\n");
        return 0;
    }
    if (strcmp(argv[1], "stop") == 0)
    {
        Board_Localization_SetEnabled(0U);
        shellPrint(shell, "ekf: stopped\r\n");
        return 0;
    }
    shellPrint(shell, "ekf status | reset | start | stop\r\n");
    return 0;
}

SHELL_EXPORT_CMD(
    SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
    ekf, Shell_CmdEkf, EKF odometry/gyro fusion commands);
