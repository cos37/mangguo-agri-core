// LetterShell commands for the FatFs logger: status, manual logs, flush,
// file listing and record readback (log dump).
#include "Board_Log.h"
#include "Board_Perf.h"
#include "Board_Shell.h"
#include "Board_Storage.h"
#include "shell.h"
#include "ff.h"
#include "main.h"
#include "FreeRTOS.h"
#include "task.h"
#include <stdlib.h>
#include <string.h>

#define LOG_DUMP_PAYLOAD_MAX   64U
#define PERF_MAX_TASKS         12U

typedef struct
{
    UBaseType_t count;
    uint32_t total;
    TaskStatus_t tasks[PERF_MAX_TASKS];
} PerfSnap_t;

static PerfSnap_t s_perf_a;
static PerfSnap_t s_perf_b;

static const char *Log_TypeName(uint8_t type)
{
    switch (type)
    {
        case BOARD_LOG_TYPE_MANUAL:
            return "manual";
        case BOARD_LOG_TYPE_SENSOR:
            return "sensor";
        case BOARD_LOG_TYPE_EVENT:
            return "event";
        default:
            return "unknown";
    }
}

static void Log_PrintStatus(void)
{
    Board_Log_Status_t st;
    const char *path;

    Board_Log_GetStatus(&st);
    path = Board_Log_GetCurrentPath();
    shellPrint(Board_Shell_Get(),
               "log: mount=%s file=%s size=%lu buffered=%lu written=%lu dropped=%lu records=%lu flush=%s\r\n",
               st.mounted ? "yes" : "no",
               (path != NULL) ? path : "-",
               (unsigned long)st.file_bytes,
               (unsigned long)st.buffered_bytes,
               (unsigned long)st.written_bytes,
               (unsigned long)st.dropped_bytes,
               (unsigned long)st.records_written,
               st.flush_pending ? "pending" : "idle");
}

static int Shell_CmdLogWrite(int argc, char *argv[])
{
    char text[256];
    size_t pos = 0U;
    int i;
    uint8_t queued;
    uint8_t flushed;

    if (argc < 3)
    {
        shellPrint(Board_Shell_Get(), "usage: log write <text...>\r\n");
        return 0;
    }
    for (i = 2; (i < argc) && (pos < (sizeof(text) - 1U)); i++)
    {
        size_t n = strlen(argv[i]);
        if ((pos > 0U) && (pos < (sizeof(text) - 1U)))
        {
            text[pos++] = ' ';
        }
        if (n > (sizeof(text) - 1U - pos))
        {
            n = sizeof(text) - 1U - pos;
        }
        memcpy(&text[pos], argv[i], n);
        pos += n;
    }
    text[pos] = '\0';

    queued = Board_Log_WriteText(text);
    flushed = Board_Log_FlushWait(2000U);
    shellPrint(Board_Shell_Get(), "log write: queued=%s flushed=%s\r\n",
               queued ? "yes" : "no (ring full)", flushed ? "yes" : "no");
    if (flushed)
    {
        Log_PrintStatus();
    }
    return 0;
}

static int Shell_CmdLogFlush(int argc, char *argv[])
{
    uint8_t flushed;

    (void)argc;
    (void)argv;
    flushed = Board_Log_FlushWait(3000U);
    shellPrint(Board_Shell_Get(), "log flush: %s\r\n", flushed ? "OK" : "FAIL");
    Log_PrintStatus();
    return 0;
}

static int Shell_CmdLogLs(int argc, char *argv[])
{
    DIR dir;
    FILINFO fno;
    FRESULT res;
    uint32_t count = 0U;

    (void)argc;
    (void)argv;
    if (!Board_Storage_IsMounted())
    {
        shellPrint(Board_Shell_Get(), "log ls: volume not mounted\r\n");
        return 0;
    }
    res = f_opendir(&dir, "0:/");
    if (res != FR_OK)
    {
        shellPrint(Board_Shell_Get(), "log ls: f_opendir=%d\r\n", (int)res);
        return 0;
    }
    for (;;)
    {
        res = f_readdir(&dir, &fno);
        if ((res != FR_OK) || (fno.fname[0] == '\0'))
        {
            break;
        }
        if ((fno.fattrib & AM_DIR) == 0U)
        {
            size_t len = strlen(fno.fname);
            if ((len > 8U) && (strncmp(fno.fname, "LOG", 3) == 0) &&
                (strcmp(fno.fname + len - 4U, ".BIN") == 0))
            {
                shellPrint(Board_Shell_Get(), "%-16s %10lu bytes\r\n",
                           fno.fname, (unsigned long)fno.fsize);
                count++;
            }
        }
    }
    (void)f_closedir(&dir);
    shellPrint(Board_Shell_Get(), "log ls: %lu file(s)\r\n", (unsigned long)count);
    return 0;
}

static int Shell_CmdLogDump(int argc, char *argv[])
{
    const char *path;
    uint32_t max_records = 32U;
    uint32_t records = 0U;
    FIL file;
    FRESULT res;
    UINT br = 0U;
    uint8_t hdr[12];
    uint8_t payload[LOG_DUMP_PAYLOAD_MAX];

    if (argc > 2)
    {
        path = argv[2];
    }
    else
    {
        path = Board_Log_GetCurrentPath();
        if (path == NULL)
        {
            path = "0:/LOG0001.BIN";
        }
    }
    if (argc > 3)
    {
        max_records = (uint32_t)strtoul(argv[3], NULL, 0);
        if (max_records == 0U)
        {
            max_records = 32U;
        }
    }
    if (!Board_Storage_IsMounted())
    {
        shellPrint(Board_Shell_Get(), "log dump: volume not mounted\r\n");
        return 0;
    }
    res = f_open(&file, path, FA_READ);
    if (res != FR_OK)
    {
        shellPrint(Board_Shell_Get(), "log dump: f_open(%s)=%d\r\n", path, (int)res);
        return 0;
    }
    shellPrint(Board_Shell_Get(), "log dump: %s\r\n", path);

    while (records < max_records)
    {
        uint16_t magic;
        uint8_t version;
        uint8_t type;
        uint32_t timestamp;
        uint16_t len;
        uint16_t flags;
        uint32_t to_read;
        uint32_t i;
        FSIZE_t payload_pos;
        UINT got = 0U;

        res = f_read(&file, hdr, sizeof(hdr), &br);
        if ((res != FR_OK) || (br == 0U))
        {
            break;
        }
        if (br != sizeof(hdr))
        {
            shellPrint(Board_Shell_Get(), "log dump: truncated header at record %lu\r\n",
                       (unsigned long)records);
            break;
        }
        magic = (uint16_t)((uint16_t)hdr[0] | ((uint16_t)hdr[1] << 8));
        version = hdr[2];
        type = hdr[3];
        timestamp = (uint32_t)hdr[4] | ((uint32_t)hdr[5] << 8) |
                    ((uint32_t)hdr[6] << 16) | ((uint32_t)hdr[7] << 24);
        len = (uint16_t)((uint16_t)hdr[8] | ((uint16_t)hdr[9] << 8));
        flags = (uint16_t)((uint16_t)hdr[10] | ((uint16_t)hdr[11] << 8));

        if ((magic != BOARD_LOG_MAGIC) || (version != BOARD_LOG_VERSION))
        {
            shellPrint(Board_Shell_Get(),
                       "log dump: bad record header at #%lu magic=0x%04X ver=%u\r\n",
                       (unsigned long)records, (unsigned)magic, (unsigned)version);
            break;
        }

        payload_pos = f_tell(&file);
        to_read = (len > LOG_DUMP_PAYLOAD_MAX) ? LOG_DUMP_PAYLOAD_MAX : (uint32_t)len;
        if (to_read > 0U)
        {
            res = f_read(&file, payload, to_read, &got);
            if ((res != FR_OK) || (got != to_read))
            {
                shellPrint(Board_Shell_Get(), "log dump: short payload at #%lu\r\n",
                           (unsigned long)records);
                break;
            }
        }
        (void)f_lseek(&file, payload_pos + (FSIZE_t)len);

        shellPrint(Board_Shell_Get(), "#%lu t=%lums type=%s id=0x%04lX len=%u: ",
                   (unsigned long)records, (unsigned long)timestamp,
                   Log_TypeName(type), (unsigned long)flags, (unsigned)len);
        if ((type == BOARD_LOG_TYPE_MANUAL) || (type == BOARD_LOG_TYPE_EVENT))
        {
            for (i = 0U; i < to_read; i++)
            {
                char c = (char)payload[i];
                shellPrint(Board_Shell_Get(), "%c", ((c >= 0x20) && (c < 0x7F)) ? c : '.');
            }
        }
        else
        {
            for (i = 0U; (i < to_read) && (i < 32U); i++)
            {
                shellPrint(Board_Shell_Get(), "%02X", (unsigned)payload[i]);
            }
        }
        if (len > to_read)
        {
            shellPrint(Board_Shell_Get(), "...");
        }
        shellPrint(Board_Shell_Get(), "\r\n");
        records++;
    }
    (void)f_close(&file);
    shellPrint(Board_Shell_Get(), "log dump: %lu record(s) shown\r\n", (unsigned long)records);
    return 0;
}

static int Shell_CmdLogBench(int argc, char *argv[])
{
    uint8_t payload[64];
    uint32_t count = 200U;
    uint32_t accepted = 0U;
    uint32_t i;
    uint32_t j;
    uint32_t t0;
    uint32_t elapsed;
    uint8_t flushed;
    Board_Log_Status_t st;

    if (argc > 2)
    {
        count = (uint32_t)strtoul(argv[2], NULL, 0);
        if (count > 2000U)
        {
            count = 2000U;
        }
    }
    for (j = 0U; j < sizeof(payload); j++)
    {
        payload[j] = (uint8_t)(j * 3U + 1U);
    }
    t0 = HAL_GetTick();
    for (i = 0U; i < count; i++)
    {
        payload[0] = (uint8_t)(i & 0xFFU);
        payload[1] = (uint8_t)((i >> 8) & 0xFFU);
        payload[2] = (uint8_t)((i >> 16) & 0xFFU);
        payload[3] = (uint8_t)((i >> 24) & 0xFFU);
        if (Board_Log_WriteSensor(0x1234U, payload, (uint16_t)sizeof(payload)))
        {
            accepted++;
        }
        if ((i & 3U) == 0U)
        {
            vTaskDelay(pdMS_TO_TICKS(1U));
        }
    }
    elapsed = HAL_GetTick() - t0;
    flushed = Board_Log_FlushWait(5000U);
    Board_Log_GetStatus(&st);
    shellPrint(Board_Shell_Get(),
               "log bench: count=%lu accepted=%lu elapsed=%lums flushed=%s dropped=%lu buffered=%lu\r\n",
               (unsigned long)count, (unsigned long)accepted,
               (unsigned long)elapsed, flushed ? "yes" : "no",
               (unsigned long)st.dropped_bytes,
               (unsigned long)st.buffered_bytes);
    Log_PrintStatus();
    return 0;
}

static void Perf_Snapshot(PerfSnap_t *snap)
{
    configRUN_TIME_COUNTER_TYPE total = 0U;

    snap->count = uxTaskGetSystemState(snap->tasks, PERF_MAX_TASKS, &total);
    snap->total = (uint32_t)total;
}

static void Perf_PrintDelta(const PerfSnap_t *a, const PerfSnap_t *b)
{
    uint32_t total;
    uint32_t idle_delta = 0U;
    UBaseType_t i;
    UBaseType_t j;

    total = b->total - a->total;
    if (total == 0U)
    {
        shellPrint(Board_Shell_Get(), "cpu: no time elapsed\r\n");
        return;
    }
    shellPrint(Board_Shell_Get(), "task       cpu%%\r\n");
    for (i = 0U; i < b->count; i++)
    {
        uint32_t delta = 0U;
        uint32_t tenths;
        uint8_t found = 0U;

        for (j = 0U; j < a->count; j++)
        {
            if (a->tasks[j].xTaskNumber == b->tasks[i].xTaskNumber)
            {
                delta = (uint32_t)(b->tasks[i].ulRunTimeCounter -
                                   a->tasks[j].ulRunTimeCounter);
                found = 1U;
                break;
            }
        }
        if (!found)
        {
            continue;
        }
        tenths = (uint32_t)(((uint64_t)delta * 1000U) / (uint64_t)total);
        shellPrint(Board_Shell_Get(), "%-10s %lu.%lu%%\r\n",
                   b->tasks[i].pcTaskName,
                   (unsigned long)(tenths / 10U), (unsigned long)(tenths % 10U));
        if (strcmp(b->tasks[i].pcTaskName, "IDLE") == 0)
        {
            idle_delta = delta;
        }
    }
    {
        uint32_t busy_tenths = 1000U -
            (uint32_t)(((uint64_t)idle_delta * 1000U) / (uint64_t)total);
        shellPrint(Board_Shell_Get(), "CPU busy: %lu.%lu%%\r\n",
                   (unsigned long)(busy_tenths / 10U),
                   (unsigned long)(busy_tenths % 10U));
    }
}

static int Shell_CmdCpu(int argc, char *argv[])
{
    uint32_t window_ms = 1000U;

    if (argc > 1)
    {
        window_ms = (uint32_t)strtoul(argv[1], NULL, 0);
        if (window_ms < 100U)
        {
            window_ms = 100U;
        }
        if (window_ms > 10000U)
        {
            window_ms = 10000U;
        }
    }
    Perf_Snapshot(&s_perf_a);
    vTaskDelay(pdMS_TO_TICKS(window_ms));
    Perf_Snapshot(&s_perf_b);
    shellPrint(Board_Shell_Get(), "cpu window=%lums\r\n", (unsigned long)window_ms);
    Perf_PrintDelta(&s_perf_a, &s_perf_b);
    return 0;
}

static int Shell_CmdLogRate(int argc, char *argv[])
{
    uint8_t payload[64];
    uint32_t hz = 100U;
    uint32_t seconds = 5U;
    uint32_t count;
    uint32_t accepted = 0U;
    uint32_t i;
    TickType_t period;
    TickType_t last;
    uint8_t flushed;
    Board_Log_Status_t st;

    if (argc > 1)
    {
        hz = (uint32_t)strtoul(argv[1], NULL, 0);
        if ((hz == 0U) || (hz > 500U))
        {
            hz = 100U;
        }
    }
    if (argc > 2)
    {
        seconds = (uint32_t)strtoul(argv[2], NULL, 0);
        if ((seconds == 0U) || (seconds > 30U))
        {
            seconds = 5U;
        }
    }
    for (i = 0U; i < sizeof(payload); i++)
    {
        payload[i] = (uint8_t)(i * 3U + 1U);
    }
    count = hz * seconds;
    period = pdMS_TO_TICKS(1000U / hz);
    if (period == 0U)
    {
        period = 1U;
    }

    Perf_Snapshot(&s_perf_a);
    last = xTaskGetTickCount();
    for (i = 0U; i < count; i++)
    {
        payload[0] = (uint8_t)(i & 0xFFU);
        payload[1] = (uint8_t)((i >> 8) & 0xFFU);
        payload[2] = (uint8_t)((i >> 16) & 0xFFU);
        payload[3] = (uint8_t)((i >> 24) & 0xFFU);
        if (Board_Log_WriteSensor(0x1234U, payload, (uint16_t)sizeof(payload)))
        {
            accepted++;
        }
        vTaskDelayUntil(&last, period);
    }
    flushed = Board_Log_FlushWait(5000U);
    Perf_Snapshot(&s_perf_b);
    Board_Log_GetStatus(&st);
    shellPrint(Board_Shell_Get(),
               "lograte: hz=%lu seconds=%lu accepted=%lu dropped=%lu flushed=%s\r\n",
               (unsigned long)hz, (unsigned long)seconds,
               (unsigned long)accepted, (unsigned long)st.dropped_bytes,
               flushed ? "yes" : "no");
    shellPrint(Board_Shell_Get(), "cpu window=%lums\r\n",
               (unsigned long)(seconds * 1000U));
    Perf_PrintDelta(&s_perf_a, &s_perf_b);
    Log_PrintStatus();
    return 0;
}

static int Shell_CmdLogInfo(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    Log_PrintStatus();
    return 0;
}

static int Shell_CmdLog(int argc, char *argv[])
{
    if (argc < 2)
    {
        return Shell_CmdLogInfo(0, NULL);
    }
    if (strcmp(argv[1], "write") == 0)
    {
        return Shell_CmdLogWrite(argc, argv);
    }
    if (strcmp(argv[1], "flush") == 0)
    {
        return Shell_CmdLogFlush(argc, argv);
    }
    if (strcmp(argv[1], "ls") == 0)
    {
        return Shell_CmdLogLs(argc, argv);
    }
    if (strcmp(argv[1], "dump") == 0)
    {
        return Shell_CmdLogDump(argc, argv);
    }
    if (strcmp(argv[1], "bench") == 0)
    {
        return Shell_CmdLogBench(argc, argv);
    }
    if (strcmp(argv[1], "info") == 0)
    {
        return Shell_CmdLogInfo(argc, argv);
    }
    shellPrint(Board_Shell_Get(),
               "usage: log [info|write <text>|flush|ls|dump [file] [max]|bench [count]]\r\n");
    return 0;
}

SHELL_EXPORT_CMD(
    SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
    log, Shell_CmdLog, FatFs logger: info/write/flush/ls/dump/bench);
SHELL_EXPORT_CMD(
    SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
    cpu, Shell_CmdCpu, per-task CPU load via DWT run-time stats: cpu [ms]);
SHELL_EXPORT_CMD(
    SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
    lograte, Shell_CmdLogRate, paced sensor logging + CPU report: lograte [hz] [seconds]);
