// ---------------------------------------------------------------------------
// Sensor / manual logging on FatFs.
//
// Producers write self-describing records into a 32KB SRAM ring buffer (short
// critical section, no SD access). A low-priority "log" task drains the ring
// in 4KB batches and appends them to 4MB segment files 0:/LOGxxxx.BIN.
//
// Current SD transport: SDIO 4-bit 24MHz interrupt/FIFO mode (`Board_Sd` uses
// HAL_SD_ReadBlocks_IT/WriteBlocks_IT). The HAL SDIO DMA path on this board
// repeatedly left the last 16 bytes untransferred (NDTR=4, timeout); it is
// kept for future work but the logging path is independent of that detail.
//
// Record header (12 bytes LE):
//   magic u16 | version u8 | type u8 | timestamp_ms u32 | length u16 | flags u16
// followed by `length` payload bytes. Manual text is stored without a NUL.
// ---------------------------------------------------------------------------
#include "Board_Log.h"
#include "Board_Storage.h"
#include "main.h"
#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BOARD_LOG_RING_BYTES        32768U
#define BOARD_LOG_BATCH_BYTES       4096U
#define BOARD_LOG_MAX_PAYLOAD       2048U
#define BOARD_LOG_FILE_MAX_BYTES    (4UL * 1024UL * 1024UL)
#define BOARD_LOG_SYNC_BYTES        16384U
#define BOARD_LOG_POLL_MS           100U
#define BOARD_LOG_HEADER_BYTES      12U

static uint8_t s_ring[BOARD_LOG_RING_BYTES] __attribute__((aligned(4)));
static uint8_t s_io[BOARD_LOG_BATCH_BYTES] __attribute__((aligned(4)));
static uint32_t s_ring_wr;
static uint32_t s_ring_rd;
static uint32_t s_ring_used;

static SemaphoreHandle_t s_lock;
static SemaphoreHandle_t s_flush_done;
static TaskHandle_t s_task;
static volatile uint8_t s_flush_request;
static uint8_t s_initialized;

static char s_path[32];
static FIL s_file;
static uint8_t s_file_open;
static uint32_t s_file_index;
static uint32_t s_file_bytes;
static uint32_t s_sync_bytes;
static uint32_t s_written_bytes;
static uint32_t s_dropped_bytes;
static uint32_t s_records;

static void Log_Put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)(v >> 8);
}

static void Log_Put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
    p[2] = (uint8_t)((v >> 16) & 0xFFU);
    p[3] = (uint8_t)((v >> 24) & 0xFFU);
}

static void Log_RingWrite(const uint8_t *src, uint32_t len)
{
    uint32_t first = BOARD_LOG_RING_BYTES - s_ring_wr;

    if (first > len)
    {
        first = len;
    }
    memcpy(&s_ring[s_ring_wr], src, first);
    if (len > first)
    {
        memcpy(&s_ring[0], src + first, len - first);
    }
    s_ring_wr = (s_ring_wr + len) % BOARD_LOG_RING_BYTES;
}

static void Log_RingRead(uint8_t *dst, uint32_t pos, uint32_t len)
{
    uint32_t first = BOARD_LOG_RING_BYTES - pos;

    if (first > len)
    {
        first = len;
    }
    memcpy(dst, &s_ring[pos], first);
    if (len > first)
    {
        memcpy(dst + first, &s_ring[0], len - first);
    }
}

static uint32_t Log_GetUsed(void)
{
    uint32_t used;

    (void)xSemaphoreTake(s_lock, portMAX_DELAY);
    used = s_ring_used;
    (void)xSemaphoreGive(s_lock);
    return used;
}

static void Log_CloseFile(void)
{
    if (s_file_open)
    {
        (void)f_close(&s_file);
        s_file_open = 0U;
    }
}

static uint32_t Log_FindNextIndex(void)
{
    DIR dir;
    FILINFO fno;
    uint32_t max_index = 0U;

    if (f_opendir(&dir, "0:/") != FR_OK)
    {
        return 1U;
    }
    for (;;)
    {
        if (f_readdir(&dir, &fno) != FR_OK || fno.fname[0] == '\0')
        {
            break;
        }
        if ((fno.fattrib & AM_DIR) != 0U)
        {
            continue;
        }
        if (strncmp(fno.fname, "LOG", 3) == 0)
        {
            char *end = NULL;
            unsigned long idx = strtoul(fno.fname + 3, &end, 10);
            if ((end != NULL) && (end != (fno.fname + 3)) &&
                (strcmp(end, ".BIN") == 0) && (idx > max_index))
            {
                max_index = (uint32_t)idx;
            }
        }
    }
    (void)f_closedir(&dir);
    return max_index + 1U;
}

static uint8_t Log_OpenNextFile(void)
{
    uint32_t idx;

    Log_CloseFile();
    idx = Log_FindNextIndex();
    if ((idx == 0U) || (idx > 9999U))
    {
        return 0U;
    }
    (void)snprintf(s_path, sizeof(s_path), "0:/LOG%04lu.BIN", (unsigned long)idx);
    if (f_open(&s_file, s_path, FA_CREATE_ALWAYS | FA_WRITE) != FR_OK)
    {
        s_path[0] = '\0';
        return 0U;
    }
    s_file_open = 1U;
    s_file_index = idx;
    s_file_bytes = 0U;
    s_sync_bytes = 0U;
    return 1U;
}

static uint8_t Log_EnsureMounted(void)
{
    if (Board_Storage_IsMounted())
    {
        return 1U;
    }
    return (Board_Storage_Mount() == FR_OK) ? 1U : 0U;
}

static uint8_t Log_WriteChunk(const uint8_t *data, uint32_t len)
{
    UINT written = 0U;
    FRESULT res;

    if (!Log_EnsureMounted())
    {
        return 0U;
    }
    if (!s_file_open && !Log_OpenNextFile())
    {
        return 0U;
    }

    res = f_write(&s_file, data, (UINT)len, &written);
    if ((res != FR_OK) || (written != (UINT)len))
    {
        Log_CloseFile();
        return 0U;
    }

    s_file_bytes += (uint32_t)written;
    s_written_bytes += (uint32_t)written;
    s_sync_bytes += (uint32_t)written;

    if (s_sync_bytes >= BOARD_LOG_SYNC_BYTES)
    {
        (void)f_sync(&s_file);
        s_sync_bytes = 0U;
    }
    if (s_file_bytes >= BOARD_LOG_FILE_MAX_BYTES)
    {
        Log_CloseFile();
        s_path[0] = '\0';
    }
    return 1U;
}

static void Log_Task(void *arg)
{
    (void)arg;

    for (;;)
    {
        uint32_t got = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(BOARD_LOG_POLL_MS));
        uint8_t force = (s_flush_request != 0U);
        uint32_t used = Log_GetUsed();

        if (used == 0U)
        {
            if (force)
            {
                if (s_file_open)
                {
                    (void)f_sync(&s_file);
                }
                s_flush_request = 0U;
                (void)xSemaphoreGive(s_flush_done);
            }
            continue;
        }

        // Accumulate small writes up to one batch unless a flush was requested.
        if (!force && (used < BOARD_LOG_BATCH_BYTES) && (got != 0U))
        {
            continue;
        }

        while (used > 0U)
        {
            uint32_t n = (used > BOARD_LOG_BATCH_BYTES) ? BOARD_LOG_BATCH_BYTES : used;

            (void)xSemaphoreTake(s_lock, portMAX_DELAY);
            Log_RingRead(s_io, s_ring_rd, n);
            (void)xSemaphoreGive(s_lock);

            if (!Log_WriteChunk(s_io, n))
            {
                vTaskDelay(pdMS_TO_TICKS(100U));
                break;
            }

            (void)xSemaphoreTake(s_lock, portMAX_DELAY);
            s_ring_rd = (s_ring_rd + n) % BOARD_LOG_RING_BYTES;
            s_ring_used -= n;
            (void)xSemaphoreGive(s_lock);

            used = Log_GetUsed();
            if (!force && (used < BOARD_LOG_BATCH_BYTES))
            {
                break;
            }
        }

        if (force && (Log_GetUsed() == 0U))
        {
            if (s_file_open)
            {
                (void)f_sync(&s_file);
            }
            s_flush_request = 0U;
            (void)xSemaphoreGive(s_flush_done);
        }
    }
}

void Board_Log_Init(void)
{
    BaseType_t result;

    if (s_initialized)
    {
        return;
    }
    s_lock = xSemaphoreCreateMutex();
    s_flush_done = xSemaphoreCreateBinary();
    configASSERT((s_lock != NULL) && (s_flush_done != NULL));

    result = xTaskCreate(Log_Task, "log", 2048U, NULL, 1U, &s_task);
    configASSERT(result == pdPASS);
    s_initialized = 1U;
}

uint8_t Board_Log_Write(uint16_t type, uint16_t flags,
                        const void *payload, uint16_t len)
{
    uint8_t header[BOARD_LOG_HEADER_BYTES];
    uint32_t total;
    uint32_t free_bytes;

    if ((len > BOARD_LOG_MAX_PAYLOAD) || ((len > 0U) && (payload == NULL)))
    {
        return 0U;
    }
    if (!s_initialized)
    {
        return 0U;
    }

    Log_Put16(&header[0], BOARD_LOG_MAGIC);
    header[2] = BOARD_LOG_VERSION;
    header[3] = (uint8_t)type;
    Log_Put32(&header[4], HAL_GetTick());
    Log_Put16(&header[8], len);
    Log_Put16(&header[10], flags);

    total = BOARD_LOG_HEADER_BYTES + (uint32_t)len;
    (void)xSemaphoreTake(s_lock, portMAX_DELAY);
    free_bytes = BOARD_LOG_RING_BYTES - s_ring_used;
    if (free_bytes < total)
    {
        s_dropped_bytes += total;
        (void)xSemaphoreGive(s_lock);
        return 0U;
    }
    Log_RingWrite(header, BOARD_LOG_HEADER_BYTES);
    if (len > 0U)
    {
        Log_RingWrite((const uint8_t *)payload, (uint32_t)len);
    }
    s_ring_used += total;
    s_records++;
    (void)xSemaphoreGive(s_lock);

    if (s_task != NULL)
    {
        (void)xTaskNotifyGive(s_task);
    }
    return 1U;
}

uint8_t Board_Log_WriteText(const char *text)
{
    size_t len;

    if (text == NULL)
    {
        return 0U;
    }
    len = strlen(text);
    if (len > BOARD_LOG_MAX_PAYLOAD)
    {
        len = BOARD_LOG_MAX_PAYLOAD;
    }
    return Board_Log_Write(BOARD_LOG_TYPE_MANUAL, 0U, text, (uint16_t)len);
}

uint8_t Board_Log_WriteSensor(uint16_t sensor_id,
                              const void *payload, uint16_t len)
{
    return Board_Log_Write(BOARD_LOG_TYPE_SENSOR, sensor_id, payload, len);
}

void Board_Log_RequestFlush(void)
{
    s_flush_request = 1U;
    if (s_task != NULL)
    {
        (void)xTaskNotifyGive(s_task);
    }
}

uint8_t Board_Log_FlushWait(uint32_t timeout_ms)
{
    BaseType_t ok;

    if ((s_flush_done == NULL) || (s_task == NULL))
    {
        return 0U;
    }
    while (xSemaphoreTake(s_flush_done, 0U) == pdTRUE)
    {
    }
    s_flush_request = 1U;
    (void)xTaskNotifyGive(s_task);
    ok = xSemaphoreTake(s_flush_done, pdMS_TO_TICKS(timeout_ms));
    return (ok == pdTRUE) ? 1U : 0U;
}

void Board_Log_GetStatus(Board_Log_Status_t *status)
{
    if (status == NULL)
    {
        return;
    }
    (void)xSemaphoreTake(s_lock, portMAX_DELAY);
    status->buffered_bytes = s_ring_used;
    status->written_bytes = s_written_bytes;
    status->dropped_bytes = s_dropped_bytes;
    status->records_written = s_records;
    status->file_index = s_file_index;
    status->file_bytes = s_file_bytes;
    status->mounted = Board_Storage_IsMounted();
    status->file_open = s_file_open;
    status->flush_pending = (s_flush_request != 0U) ? 1U : 0U;
    (void)xSemaphoreGive(s_lock);
}

const char *Board_Log_GetCurrentPath(void)
{
    return (s_path[0] != '\0') ? s_path : NULL;
}

FRESULT Board_Log_ReadFile(const char *path, uint32_t offset,
                           void *buf, uint32_t len, uint32_t *read_count)
{
    FIL file;
    FRESULT res;
    UINT got = 0U;

    if ((path == NULL) || (buf == NULL) || (read_count == NULL))
    {
        return FR_INVALID_PARAMETER;
    }
    *read_count = 0U;
    res = f_open(&file, path, FA_READ);
    if (res != FR_OK)
    {
        return res;
    }
    res = f_lseek(&file, offset);
    if (res == FR_OK)
    {
        res = f_read(&file, buf, (UINT)len, &got);
        *read_count = (uint32_t)got;
    }
    (void)f_close(&file);
    return res;
}
