/* Minimal FatFs R0.16 API subset used by BSP/Src/Board_ShellFs.c.
 * Host tests link stub_fs.c, an in-memory FAT-like filesystem, instead of the
 * real SDIO/FatFs stack. Numeric FRESULT values and mode flags match ff.h. */
#ifndef STUB_FF_H
#define STUB_FF_H

#include <stdint.h>

typedef unsigned int UINT;
typedef unsigned char BYTE;
typedef uint16_t WORD;
typedef uint32_t DWORD;
typedef uint32_t FSIZE_t;
typedef char TCHAR;

typedef enum {
    FR_OK = 0,
    FR_DISK_ERR,
    FR_INT_ERR,
    FR_NOT_READY,
    FR_NO_FILE,
    FR_NO_PATH,
    FR_INVALID_NAME,
    FR_DENIED,
    FR_EXIST,
    FR_INVALID_OBJECT,
    FR_WRITE_PROTECTED,
    FR_INVALID_DRIVE,
    FR_NOT_ENABLED,
    FR_NO_FILESYSTEM,
    FR_MKFS_ABORTED,
    FR_TIMEOUT,
    FR_LOCKED,
    FR_NOT_ENOUGH_CORE,
    FR_TOO_MANY_OPEN_FILES,
    FR_INVALID_PARAMETER
} FRESULT;

typedef struct {
    int used;
    int idx;
    uint32_t fptr;
    BYTE mode;
} FIL;

typedef struct {
    FSIZE_t fsize;
    BYTE fattrib;
    char fname[256];
} FILINFO;

#define FA_READ         0x01
#define FA_WRITE        0x02
#define FA_OPEN_EXISTING 0x00
#define FA_CREATE_NEW   0x04
#define FA_CREATE_ALWAYS 0x08
#define FA_OPEN_ALWAYS  0x10
#define FA_OPEN_APPEND  0x30

#define AM_DIR          0x10

/* FatFs convenience macros used by the shell commands. */
#define f_tell(fp)      ((uint32_t)((fp)->fptr))

FRESULT f_open(FIL *fp, const TCHAR *path, BYTE mode);
FRESULT f_close(FIL *fp);
FRESULT f_read(FIL *fp, void *buff, UINT btr, UINT *br);
FRESULT f_write(FIL *fp, const void *buff, UINT btw, UINT *bw);
FRESULT f_lseek(FIL *fp, FSIZE_t ofs);
FRESULT f_sync(FIL *fp);
FRESULT f_stat(const TCHAR *path, FILINFO *fno);
FRESULT f_mkdir(const TCHAR *path);
FRESULT f_chdir(const TCHAR *path);
FRESULT f_getcwd(TCHAR *buff, UINT len);

#endif /* STUB_FF_H */
