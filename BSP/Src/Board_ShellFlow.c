// LetterShell 测试指令：LC307 光流模块状态/实时帧/离线帧解析。
// 正式控制/EKF 请调用 Board_Flow_GetSnapshot()，不要通过这些命令取数据。
#include "Board_Flow.h"
#include "Board_Config.h"
#include "Board_Shell.h"
#include "lc307.h"
#include "shell.h"
#include "main.h"
#include "FreeRTOS.h"
#include "task.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

static int Flow_ParseHexNibble(char c)
{
    if ((c >= '0') && (c <= '9'))
    {
        return (int)(c - '0');
    }
    if ((c >= 'a') && (c <= 'f'))
    {
        return (int)(c - 'a') + 10;
    }
    if ((c >= 'A') && (c <= 'F'))
    {
        return (int)(c - 'A') + 10;
    }
    return -1;
}

static void Flow_PrintData(Shell *shell, const lc307_data_t *data)
{
    int32_t wx_milli = (int32_t)(data->flow_x_rad_s * 1000.0f);
    int32_t wy_milli = (int32_t)(data->flow_y_rad_s * 1000.0f);
    int32_t wx_abs = (wx_milli < 0) ? -wx_milli : wx_milli;
    int32_t wy_abs = (wy_milli < 0) ? -wy_milli : wy_milli;

    shellPrint(shell,
               "x=%d y=%d wx=%s%ld.%03ld wy=%s%ld.%03ld rad/s q=%u valid=%u "
               "t=%uus dist=%u ver=%u\r\n",
               (int)data->flow_x, (int)data->flow_y,
               (wx_milli < 0) ? "-" : "", (long)(wx_abs / 1000),
               (long)(wx_abs % 1000),
               (wy_milli < 0) ? "-" : "", (long)(wy_abs / 1000),
               (long)(wy_abs % 1000),
               (unsigned)data->quality, (unsigned)data->valid,
               (unsigned)data->timespan_us, (unsigned)data->ground_distance,
               (unsigned)data->version);
}

static void Flow_PrintStatus(Shell *shell)
{
    Board_Flow_Snapshot_t snap;
    uint32_t age_ms;

    if (!Board_Flow_GetSnapshot(&snap))
    {
        shellPrint(shell, "flow: snapshot unavailable\r\n");
        return;
    }
    age_ms = (snap.last_frame_ms != 0U) ? (HAL_GetTick() - snap.last_frame_ms) : 0U;
    shellPrint(shell,
               "flow: ready=%u valid=%u frames=%lu csum_err=%lu fmt_err=%lu "
               "invalid=%lu config_try=%lu age=%lums\r\n",
               (unsigned)snap.ready, (unsigned)snap.valid,
               (unsigned long)snap.frames,
               (unsigned long)snap.checksum_errors,
               (unsigned long)snap.format_errors,
               (unsigned long)snap.invalid_frames,
               (unsigned long)snap.config_attempts,
               (unsigned long)age_ms);
    if (snap.frames > 0U)
    {
        Flow_PrintData(shell, &snap.data);
    }
    shellPrint(shell,
               "flow raw: valid_frames=%lu sum_x=%ld sum_y=%ld max|x|=%ld max|y|=%ld t_us=%lu\r\n",
               (unsigned long)snap.valid_frames, (long)snap.sum_x,
               (long)snap.sum_y, (long)snap.max_abs_x,
               (long)snap.max_abs_y, (unsigned long)snap.sum_timespan_us);
    if ((snap.valid_frames > 0U) && (snap.sum_timespan_us > 0U))
    {
        float avg_dt_s = ((float)snap.sum_timespan_us /
                          (float)snap.valid_frames) / 1000000.0f;
        float mag = hypotf((float)snap.sum_x, (float)snap.sum_y);
        float dist_mm = mag * avg_dt_s * (1.0f / 200.0f) *
                        BOARD_FLOW_HEIGHT_M * BOARD_FLOW_SCALE * 1000.0f;
        /* 仅供诊断：假设 timespan 基本恒定；逐帧用 firmware 的 flow_dt 更准。 */
        shellPrint(shell,
                   "flow raw dist: mag=%ldmm avg_t=%ldus (height_mm=%ld scale_x100=%ld)\r\n",
                   (long)dist_mm, (long)(avg_dt_s * 1000000.0f),
                   (long)(BOARD_FLOW_HEIGHT_M * 1000.0f),
                   (long)(BOARD_FLOW_SCALE * 100.0f));
    }
}

static int Shell_FlowDecode(Shell *shell, int argc, char *argv[])
{
    uint8_t frame[LC307_FRAME_LEN];
    lc307_t flow;
    lc307_data_t data;
    size_t handled;
    uint32_t i;
    const char *hex;

    if (argc < 3)
    {
        shellPrint(shell, "usage: flow decode <28 hex chars, no spaces>\r\n");
        return -1;
    }
    hex = argv[2];
    if (strlen(hex) != (LC307_FRAME_LEN * 2U))
    {
        shellPrint(shell, "flow decode: need exactly 28 hex chars\r\n");
        return -1;
    }
    for (i = 0U; i < LC307_FRAME_LEN; i++)
    {
        int hi = Flow_ParseHexNibble(hex[i * 2U]);
        int lo = Flow_ParseHexNibble(hex[i * 2U + 1U]);
        if ((hi < 0) || (lo < 0))
        {
            shellPrint(shell, "flow decode: bad hex at byte %lu\r\n",
                       (unsigned long)i);
            return -1;
        }
        frame[i] = (uint8_t)((hi << 4) | lo);
    }
    lc307_init(&flow);
    handled = lc307_parse_bytes(&flow, frame, sizeof(frame));
    shellPrint(shell, "flow decode: frames=%lu csum_err=%lu fmt_err=%lu\r\n",
               (unsigned long)flow.frame_count,
               (unsigned long)flow.checksum_errors,
               (unsigned long)flow.format_errors);
    if (handled > 0U)
    {
        (void)lc307_get_data(&flow, &data);
        Flow_PrintData(shell, &data);
    }
    else
    {
        shellPrint(shell, "flow decode: no valid frame\r\n");
    }
    return 0;
}

static int Shell_FlowTest(Shell *shell, int argc, char *argv[])
{
    uint32_t duration_ms = 1000U;
    uint32_t start_ms;
    uint32_t last_frames = 0U;
    Board_Flow_Snapshot_t snap;

    if (argc > 2)
    {
        duration_ms = (uint32_t)strtoul(argv[2], NULL, 0);
        if (duration_ms < 100U)
        {
            duration_ms = 100U;
        }
        if (duration_ms > 10000U)
        {
            duration_ms = 10000U;
        }
    }
    start_ms = HAL_GetTick();
    if (!Board_Flow_GetSnapshot(&snap))
    {
        shellPrint(shell, "flow: snapshot unavailable\r\n");
        return -1;
    }
    last_frames = snap.frames;
    while ((HAL_GetTick() - start_ms) < duration_ms)
    {
        if (Board_Flow_GetSnapshot(&snap))
        {
            if (snap.frames != last_frames)
            {
                last_frames = snap.frames;
                shellPrint(shell, "frame=%lu age=%lums ",
                           (unsigned long)snap.frames,
                           (unsigned long)((snap.last_frame_ms != 0U) ?
                                           (HAL_GetTick() - snap.last_frame_ms) : 0U));
                Flow_PrintData(shell, &snap.data);
            }
        }
        vTaskDelay(pdMS_TO_TICKS(10U));
    }
    Flow_PrintStatus(shell);
    return 0;
}

static int Shell_CmdFlow(int argc, char *argv[])
{
    Shell *shell = Board_Shell_Get();

    if (argc < 2)
    {
        shellPrint(shell,
                   "flow status | test [ms] | init | reset | decode <28 hex chars>\r\n");
        return 0;
    }
    if (strcmp(argv[1], "status") == 0)
    {
        Flow_PrintStatus(shell);
        return 0;
    }
    if (strcmp(argv[1], "test") == 0)
    {
        return Shell_FlowTest(shell, argc, argv);
    }
    if (strcmp(argv[1], "init") == 0)
    {
        Board_Flow_RequestInit();
        shellPrint(shell, "flow: init requested (listen/config in background)\r\n");
        return 0;
    }
    if (strcmp(argv[1], "reset") == 0)
    {
        Board_Flow_ResetStats();
        shellPrint(shell, "flow: raw stats reset requested\r\n");
        return 0;
    }
    if (strcmp(argv[1], "decode") == 0)
    {
        return Shell_FlowDecode(shell, argc, argv);
    }
    shellPrint(shell,
               "flow status | test [ms] | init | reset | decode <28 hex chars>\r\n");
    return 0;
}

SHELL_EXPORT_CMD(
    SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
    flow, Shell_CmdFlow, LC307 optical flow: status/test/init/decode);
