#ifndef BOARD_LOG_H
#define BOARD_LOG_H

#include <stdint.h>
#include "ff.h"

// Record type tags. `flags` carries a per-type identifier (e.g. sensor id).
#define BOARD_LOG_TYPE_MANUAL   0x01U   // text written by `log write`
#define BOARD_LOG_TYPE_SENSOR   0x02U   // binary sensor payload
#define BOARD_LOG_TYPE_EVENT    0x03U   // short event/state text or binary

// On-disk record header (12 bytes, little-endian):
//   magic u16 | version u8 | type u8 | timestamp_ms u32 | length u16 | flags u16
#define BOARD_LOG_MAGIC         0x4C47U  // 'LG'
#define BOARD_LOG_VERSION       1U

typedef struct
{
    uint32_t buffered_bytes;   // bytes waiting in the SRAM ring
    uint32_t written_bytes;    // bytes (headers+payload) written to SD
    uint32_t dropped_bytes;    // bytes dropped because the ring was full
    uint32_t records_written;  // records accepted (and eventually written)
    uint32_t file_index;       // current LOGxxxx.BIN index
    uint32_t file_bytes;       // size of the current log file
    uint8_t  mounted;          // FatFs volume mounted
    uint8_t  file_open;        // current log file open
    uint8_t  flush_pending;    // a flush request is pending
} Board_Log_Status_t;

// Creates the ring buffer, mutexes and the low-priority "log" task.
// Called once from App_Init() before the scheduler starts.
void Board_Log_Init(void);

// Enqueue one record. Task context only; returns 1 on success, 0 if the ring
// is full or the record is invalid. `len` must be <= 2048 bytes.
uint8_t Board_Log_Write(uint16_t type, uint16_t flags,
                        const void *payload, uint16_t len);

// Convenience wrappers: manual text and a sensor payload identified by id.
uint8_t Board_Log_WriteText(const char *text);
uint8_t Board_Log_WriteSensor(uint16_t sensor_id,
                              const void *payload, uint16_t len);

// Ask the logger to write out all buffered records; FlushWait blocks until
// done or the timeout expires (returns 1 on success).
void Board_Log_RequestFlush(void);
uint8_t Board_Log_FlushWait(uint32_t timeout_ms);

void Board_Log_GetStatus(Board_Log_Status_t *status);
const char *Board_Log_GetCurrentPath(void);

// FatFs read helper for log readback/export. `offset` is relative to the file.
FRESULT Board_Log_ReadFile(const char *path, uint32_t offset,
                           void *buf, uint32_t len, uint32_t *read_count);

#endif /* BOARD_LOG_H */
