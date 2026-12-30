/* In-memory FatFs stub for host-testing BSP/Src/Board_ShellFs.c.
 * Models just enough of R0.16: paths relative to cwd (like FF_FS_RPATH=2),
 * LFN ASCII names, create/open/append/truncate, short writes when "disk" is
 * full, read/write/seek/sync/close, stat/mkdir/chdir/getcwd, and one-shot
 * error injection. It is NOT a FAT implementation; only the API semantics
 * the shell commands rely on are modelled. */
#include "stub_fs.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

#define STUB_MAX_FILES  24
#define STUB_MAX_DIRS   24
#define STUB_MAX_DATA   16384
#define STUB_MAX_PATH   128

typedef struct
{
    int used;
    char path[STUB_MAX_PATH];
    uint32_t size;
    uint8_t data[STUB_MAX_DATA];
} StubFile_t;

typedef struct
{
    int used;
    char path[STUB_MAX_PATH];
} StubDir_t;

typedef struct
{
    FRESULT res;
    int skip;
} FailSlot_t;

static StubFile_t s_files[STUB_MAX_FILES];
static StubDir_t s_dirs[STUB_MAX_DIRS];
static char s_cwd[STUB_MAX_PATH] = "/";
static int s_mounted = 1;
static int s_ready = 1;
static uint32_t s_capacity = STUB_MAX_DATA;

static FailSlot_t s_fail_open = {FR_OK, 0};
static FailSlot_t s_fail_read = {FR_OK, 0};
static FailSlot_t s_fail_write = {FR_OK, 0};
static FailSlot_t s_fail_sync = {FR_OK, 0};
static FailSlot_t s_fail_close = {FR_OK, 0};
static FailSlot_t s_fail_stat = {FR_OK, 0};
static FailSlot_t s_fail_mkdir = {FR_OK, 0};
static FailSlot_t s_fail_getcwd = {FR_OK, 0};

static int path_eq(const char *a, const char *b)
{
    while ((*a != '\0') && (*b != '\0'))
    {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
        {
            return 0;
        }
        a++;
        b++;
    }
    return ((*a == '\0') && (*b == '\0')) ? 1 : 0;
}

static FRESULT fail_check(FailSlot_t *slot)
{
    if (slot->res == FR_OK)
    {
        return FR_OK;
    }
    if (slot->skip > 0)
    {
        slot->skip--;
        return FR_OK;
    }
    {
        FRESULT res = slot->res;
        slot->res = FR_OK;
        slot->skip = 0;
        return res;
    }
}

static void fail_arm(FailSlot_t *slot, FRESULT res, int skip)
{
    slot->res = res;
    slot->skip = (skip < 0) ? 0 : skip;
}

/* Normalise path to "/a/b": strip "0:", resolve relative against cwd, handle
 * "." and "..", collapse slashes. Returns 0 on success, -1 if too long. */
static int canon(const char *in, char *out, size_t out_size)
{
    char combined[STUB_MAX_PATH * 3];
    char result[STUB_MAX_PATH];
    const char *p = in;
    const char *q;
    size_t rlen = 0U;

    if ((in == NULL) || (*in == '\0'))
    {
        return -1;
    }
    if ((p[0] == '0') && (p[1] == ':'))
    {
        p += 2;
    }
    if (*p == '\0')
    {
        return -1;
    }
    if (*p == '/')
    {
        (void)snprintf(combined, sizeof(combined), "%s", p);
    }
    else
    {
        (void)snprintf(combined, sizeof(combined), "%s/%s", s_cwd, p);
    }

    result[0] = '\0';
    q = combined;
    while (*q != '\0')
    {
        const char *start;
        size_t n;

        while (*q == '/')
        {
            q++;
        }
        if (*q == '\0')
        {
            break;
        }
        start = q;
        while ((*q != '\0') && (*q != '/'))
        {
            q++;
        }
        n = (size_t)(q - start);
        if ((n == 1U) && (start[0] == '.'))
        {
            continue;
        }
        if ((n == 2U) && (start[0] == '.') && (start[1] == '.'))
        {
            while ((rlen > 0U) && (result[rlen - 1U] != '/'))
            {
                rlen--;
            }
            if ((rlen > 0U) && (result[rlen - 1U] == '/'))
            {
                rlen--;
            }
            result[rlen] = '\0';
            continue;
        }
        if ((rlen + 1U + n + 1U) > out_size)
        {
            return -1;
        }
        result[rlen] = '/';
        rlen++;
        memcpy(&result[rlen], start, n);
        rlen += n;
        result[rlen] = '\0';
    }
    if (rlen == 0U)
    {
        if (out_size < 2U)
        {
            return -1;
        }
        result[0] = '/';
        result[1] = '\0';
        rlen = 1U;
    }
    if ((rlen + 1U) > out_size)
    {
        return -1;
    }
    memcpy(out, result, rlen + 1U);
    return 0;
}

static void parent_of(const char *path, char *parent, size_t parent_size)
{
    size_t len = strlen(path);
    size_t i = len;

    while ((i > 0U) && (path[i - 1U] != '/'))
    {
        i--;
    }
    if (i <= 1U)
    {
        (void)snprintf(parent, parent_size, "/");
    }
    else
    {
        size_t n = i - 1U;
        if (n >= parent_size)
        {
            n = parent_size - 1U;
        }
        memcpy(parent, path, n);
        parent[n] = '\0';
    }
}

static int dir_lookup(const char *path)
{
    int i;

    if (path_eq(path, "/"))
    {
        return 1;
    }
    for (i = 0; i < STUB_MAX_DIRS; i++)
    {
        if (s_dirs[i].used && path_eq(s_dirs[i].path, path))
        {
            return 1;
        }
    }
    return 0;
}

static int file_lookup(const char *path)
{
    int i;

    for (i = 0; i < STUB_MAX_FILES; i++)
    {
        if (s_files[i].used && path_eq(s_files[i].path, path))
        {
            return i;
        }
    }
    return -1;
}

static int file_alloc(void)
{
    int i;

    for (i = 0; i < STUB_MAX_FILES; i++)
    {
        if (!s_files[i].used)
        {
            return i;
        }
    }
    return -1;
}

static int dir_alloc(void)
{
    int i;

    for (i = 0; i < STUB_MAX_DIRS; i++)
    {
        if (!s_dirs[i].used)
        {
            return i;
        }
    }
    return -1;
}

static int add_dir_recursive(const char *path)
{
    char parent[STUB_MAX_PATH];
    int idx;

    if (dir_lookup(path))
    {
        return 0;
    }
    if (file_lookup(path) >= 0)
    {
        return -1;
    }
    parent_of(path, parent, sizeof(parent));
    if (!path_eq(parent, "/") && !dir_lookup(parent))
    {
        if (add_dir_recursive(parent) != 0)
        {
            return -1;
        }
    }
    idx = dir_alloc();
    if (idx < 0)
    {
        return -1;
    }
    s_dirs[idx].used = 1;
    (void)snprintf(s_dirs[idx].path, sizeof(s_dirs[idx].path), "%s", path);
    return 0;
}

/* ------------------------------------------------------------------------- */
/* Test-control API                                                          */
/* ------------------------------------------------------------------------- */

void StubFs_Reset(void)
{
    memset(s_files, 0, sizeof(s_files));
    memset(s_dirs, 0, sizeof(s_dirs));
    (void)snprintf(s_cwd, sizeof(s_cwd), "/");
    s_mounted = 1;
    s_ready = 1;
    s_capacity = STUB_MAX_DATA;
    s_fail_open = (FailSlot_t){FR_OK, 0};
    s_fail_read = (FailSlot_t){FR_OK, 0};
    s_fail_write = (FailSlot_t){FR_OK, 0};
    s_fail_sync = (FailSlot_t){FR_OK, 0};
    s_fail_close = (FailSlot_t){FR_OK, 0};
    s_fail_stat = (FailSlot_t){FR_OK, 0};
    s_fail_mkdir = (FailSlot_t){FR_OK, 0};
    s_fail_getcwd = (FailSlot_t){FR_OK, 0};
}

void StubFs_SetMounted(int mounted)
{
    s_mounted = (mounted != 0) ? 1 : 0;
}

void StubFs_SetReady(int ready)
{
    s_ready = (ready != 0) ? 1 : 0;
}

void StubFs_SetCapacity(uint32_t bytes)
{
    s_capacity = (bytes > STUB_MAX_DATA) ? STUB_MAX_DATA : bytes;
}

int StubFs_IsMounted(void)
{
    return s_mounted;
}

int StubFs_IsReady(void)
{
    return s_ready;
}

void StubFs_FailOpen(FRESULT res, int skip)
{
    fail_arm(&s_fail_open, res, skip);
}

void StubFs_FailRead(FRESULT res, int skip)
{
    fail_arm(&s_fail_read, res, skip);
}

void StubFs_FailWrite(FRESULT res, int skip)
{
    fail_arm(&s_fail_write, res, skip);
}

void StubFs_FailSync(FRESULT res, int skip)
{
    fail_arm(&s_fail_sync, res, skip);
}

void StubFs_FailClose(FRESULT res, int skip)
{
    fail_arm(&s_fail_close, res, skip);
}

void StubFs_FailStat(FRESULT res, int skip)
{
    fail_arm(&s_fail_stat, res, skip);
}

void StubFs_FailMkdir(FRESULT res, int skip)
{
    fail_arm(&s_fail_mkdir, res, skip);
}

void StubFs_FailGetCwd(FRESULT res, int skip)
{
    fail_arm(&s_fail_getcwd, res, skip);
}

int StubFs_SetCwd(const char *path)
{
    char c[STUB_MAX_PATH];

    if (canon(path, c, sizeof(c)) != 0)
    {
        return -1;
    }
    if (!dir_lookup(c))
    {
        return -1;
    }
    (void)snprintf(s_cwd, sizeof(s_cwd), "%s", c);
    return 0;
}

int StubFs_AddDir(const char *path)
{
    char c[STUB_MAX_PATH];

    if (canon(path, c, sizeof(c)) != 0)
    {
        return -1;
    }
    return add_dir_recursive(c);
}

int StubFs_PutFile(const char *path, const void *data, uint32_t len)
{
    char c[STUB_MAX_PATH];
    char parent[STUB_MAX_PATH];
    int idx;

    if ((len > STUB_MAX_DATA) || (canon(path, c, sizeof(c)) != 0) || dir_lookup(c))
    {
        return -1;
    }
    parent_of(c, parent, sizeof(parent));
    if (!dir_lookup(parent))
    {
        return -1;
    }
    idx = file_lookup(c);
    if (idx < 0)
    {
        idx = file_alloc();
        if (idx < 0)
        {
            return -1;
        }
        s_files[idx].used = 1;
        (void)snprintf(s_files[idx].path, sizeof(s_files[idx].path), "%s", c);
    }
    s_files[idx].size = len;
    if ((len > 0U) && (data != NULL))
    {
        memcpy(s_files[idx].data, data, len);
    }
    return 0;
}

int StubFs_ReadAll(const char *path, void *out, uint32_t out_size, uint32_t *len)
{
    char c[STUB_MAX_PATH];
    int idx;
    uint32_t n;

    if (canon(path, c, sizeof(c)) != 0)
    {
        return -1;
    }
    idx = file_lookup(c);
    if (idx < 0)
    {
        return -1;
    }
    n = s_files[idx].size;
    if (len != NULL)
    {
        *len = n;
    }
    if ((out != NULL) && (out_size > 0U))
    {
        uint32_t copy = (n > out_size) ? out_size : n;
        memcpy(out, s_files[idx].data, copy);
    }
    return 0;
}

int StubFs_Exists(const char *path)
{
    char c[STUB_MAX_PATH];

    if (canon(path, c, sizeof(c)) != 0)
    {
        return 0;
    }
    return (dir_lookup(c) || (file_lookup(c) >= 0)) ? 1 : 0;
}

int StubFs_IsDir(const char *path)
{
    char c[STUB_MAX_PATH];

    if (canon(path, c, sizeof(c)) != 0)
    {
        return 0;
    }
    return dir_lookup(c);
}

uint32_t StubFs_Size(const char *path)
{
    char c[STUB_MAX_PATH];
    int idx;

    if (canon(path, c, sizeof(c)) != 0)
    {
        return 0U;
    }
    idx = file_lookup(c);
    return (idx >= 0) ? s_files[idx].size : 0U;
}

/* ------------------------------------------------------------------------- */
/* FatFs API subset                                                          */
/* ------------------------------------------------------------------------- */

FRESULT f_open(FIL *fp, const TCHAR *path, BYTE mode)
{
    char c[STUB_MAX_PATH];
    char parent[STUB_MAX_PATH];
    FRESULT res;
    int idx;

    if (fp == NULL)
    {
        return FR_INVALID_PARAMETER;
    }
    memset(fp, 0, sizeof(*fp));
    fp->idx = -1;
    res = fail_check(&s_fail_open);
    if (res != FR_OK)
    {
        return res;
    }
    if (!s_mounted)
    {
        return FR_NOT_ENABLED;
    }
    if (!s_ready)
    {
        return FR_NOT_READY;
    }
    if (canon(path, c, sizeof(c)) != 0)
    {
        return FR_INVALID_NAME;
    }
    if (dir_lookup(c) || path_eq(c, "/"))
    {
        return FR_NO_FILE; /* opening a directory fails like FatFs */
    }
    idx = file_lookup(c);
    if (idx >= 0)
    {
        if ((mode & FA_CREATE_NEW) != 0U)
        {
            return FR_EXIST;
        }
        if ((mode & FA_CREATE_ALWAYS) != 0U)
        {
            s_files[idx].size = 0U;
        }
    }
    else
    {
        if ((mode & (FA_CREATE_NEW | FA_CREATE_ALWAYS | FA_OPEN_ALWAYS)) == 0U)
        {
            return FR_NO_FILE;
        }
        parent_of(c, parent, sizeof(parent));
        if (!dir_lookup(parent))
        {
            return FR_NO_PATH;
        }
        idx = file_alloc();
        if (idx < 0)
        {
            return FR_DENIED;
        }
        s_files[idx].used = 1;
        s_files[idx].size = 0U;
        (void)snprintf(s_files[idx].path, sizeof(s_files[idx].path), "%s", c);
    }
    fp->used = 1;
    fp->idx = idx;
    fp->mode = mode;
    fp->fptr = 0U;
    if ((mode & FA_OPEN_APPEND) == FA_OPEN_APPEND)
    {
        fp->fptr = s_files[idx].size;
    }
    return FR_OK;
}

FRESULT f_close(FIL *fp)
{
    FRESULT res;

    if ((fp == NULL) || (fp->used == 0) || (fp->idx < 0) || (fp->idx >= STUB_MAX_FILES))
    {
        return FR_INVALID_OBJECT;
    }
    res = fail_check(&s_fail_close);
    if (res != FR_OK)
    {
        return res;
    }
    fp->used = 0;
    fp->idx = -1;
    return FR_OK;
}

FRESULT f_read(FIL *fp, void *buff, UINT btr, UINT *br)
{
    StubFile_t *f;
    uint32_t avail;
    UINT n;
    FRESULT res;

    if (br != NULL)
    {
        *br = 0U;
    }
    if ((fp == NULL) || (fp->used == 0) || (fp->idx < 0) || (fp->idx >= STUB_MAX_FILES))
    {
        return FR_INVALID_OBJECT;
    }
    res = fail_check(&s_fail_read);
    if (res != FR_OK)
    {
        return res;
    }
    if (!s_ready)
    {
        return FR_NOT_READY;
    }
    if ((fp->mode & FA_READ) == 0U)
    {
        return FR_DENIED;
    }
    f = &s_files[fp->idx];
    if (fp->fptr >= f->size)
    {
        return FR_OK;
    }
    avail = f->size - fp->fptr;
    n = btr;
    if ((uint32_t)n > avail)
    {
        n = (UINT)avail;
    }
    memcpy(buff, &f->data[fp->fptr], n);
    fp->fptr += n;
    if (br != NULL)
    {
        *br = n;
    }
    return FR_OK;
}

FRESULT f_write(FIL *fp, const void *buff, UINT btw, UINT *bw)
{
    StubFile_t *f;
    uint32_t remain;
    UINT n;
    FRESULT res;

    if (bw != NULL)
    {
        *bw = 0U;
    }
    if ((fp == NULL) || (fp->used == 0) || (fp->idx < 0) || (fp->idx >= STUB_MAX_FILES))
    {
        return FR_INVALID_OBJECT;
    }
    res = fail_check(&s_fail_write);
    if (res != FR_OK)
    {
        return res;
    }
    if (!s_ready)
    {
        return FR_NOT_READY;
    }
    if ((fp->mode & FA_WRITE) == 0U)
    {
        return FR_DENIED;
    }
    f = &s_files[fp->idx];
    if (fp->fptr >= s_capacity)
    {
        return FR_OK; /* disk full: short write, like FatFs */
    }
    remain = s_capacity - fp->fptr;
    if (remain > (STUB_MAX_DATA - fp->fptr))
    {
        remain = STUB_MAX_DATA - fp->fptr;
    }
    n = btw;
    if ((uint32_t)n > remain)
    {
        n = (UINT)remain;
    }
    if (fp->fptr > f->size)
    {
        memset(&f->data[f->size], 0, fp->fptr - f->size);
    }
    if (n > 0U)
    {
        memcpy(&f->data[fp->fptr], buff, n);
        fp->fptr += n;
        if (fp->fptr > f->size)
        {
            f->size = fp->fptr;
        }
    }
    if (bw != NULL)
    {
        *bw = n;
    }
    return FR_OK;
}

FRESULT f_lseek(FIL *fp, FSIZE_t ofs)
{
    if ((fp == NULL) || (fp->used == 0) || (fp->idx < 0) || (fp->idx >= STUB_MAX_FILES))
    {
        return FR_INVALID_OBJECT;
    }
    fp->fptr = ofs;
    return FR_OK;
}

FRESULT f_sync(FIL *fp)
{
    FRESULT res;

    if ((fp == NULL) || (fp->used == 0) || (fp->idx < 0) || (fp->idx >= STUB_MAX_FILES))
    {
        return FR_INVALID_OBJECT;
    }
    res = fail_check(&s_fail_sync);
    return res;
}

FRESULT f_stat(const TCHAR *path, FILINFO *fno)
{
    char c[STUB_MAX_PATH];
    char parent[STUB_MAX_PATH];
    FRESULT res;
    int idx;

    res = fail_check(&s_fail_stat);
    if (res != FR_OK)
    {
        return res;
    }
    if (!s_mounted)
    {
        return FR_NOT_ENABLED;
    }
    if (!s_ready)
    {
        return FR_NOT_READY;
    }
    if (canon(path, c, sizeof(c)) != 0)
    {
        return FR_INVALID_NAME;
    }
    if (fno != NULL)
    {
        memset(fno, 0, sizeof(*fno));
    }
    if (dir_lookup(c))
    {
        if (fno != NULL)
        {
            fno->fattrib = AM_DIR;
            fno->fsize = 0U;
            (void)snprintf(fno->fname, sizeof(fno->fname), "%s", c);
        }
        return FR_OK;
    }
    idx = file_lookup(c);
    if (idx >= 0)
    {
        if (fno != NULL)
        {
            fno->fattrib = 0U;
            fno->fsize = s_files[idx].size;
            (void)snprintf(fno->fname, sizeof(fno->fname), "%s", c);
        }
        return FR_OK;
    }
    parent_of(c, parent, sizeof(parent));
    if (!dir_lookup(parent))
    {
        return FR_NO_PATH;
    }
    return FR_NO_FILE;
}

FRESULT f_mkdir(const TCHAR *path)
{
    char c[STUB_MAX_PATH];
    char parent[STUB_MAX_PATH];
    FRESULT res;
    int idx;

    res = fail_check(&s_fail_mkdir);
    if (res != FR_OK)
    {
        return res;
    }
    if (!s_mounted)
    {
        return FR_NOT_ENABLED;
    }
    if (!s_ready)
    {
        return FR_NOT_READY;
    }
    if (canon(path, c, sizeof(c)) != 0)
    {
        return FR_INVALID_NAME;
    }
    if (path_eq(c, "/") || dir_lookup(c) || (file_lookup(c) >= 0))
    {
        return FR_EXIST;
    }
    parent_of(c, parent, sizeof(parent));
    if (!dir_lookup(parent))
    {
        return FR_NO_PATH;
    }
    idx = dir_alloc();
    if (idx < 0)
    {
        return FR_DENIED;
    }
    s_dirs[idx].used = 1;
    (void)snprintf(s_dirs[idx].path, sizeof(s_dirs[idx].path), "%s", c);
    return FR_OK;
}

FRESULT f_chdir(const TCHAR *path)
{
    char c[STUB_MAX_PATH];

    if (!s_mounted)
    {
        return FR_NOT_ENABLED;
    }
    if (!s_ready)
    {
        return FR_NOT_READY;
    }
    if (canon(path, c, sizeof(c)) != 0)
    {
        return FR_INVALID_NAME;
    }
    if (!dir_lookup(c))
    {
        return FR_NO_PATH;
    }
    (void)snprintf(s_cwd, sizeof(s_cwd), "%s", c);
    return FR_OK;
}

FRESULT f_getcwd(TCHAR *buff, UINT len)
{
    FRESULT res;
    size_t n;

    res = fail_check(&s_fail_getcwd);
    if (res != FR_OK)
    {
        return res;
    }
    if (!s_mounted)
    {
        return FR_NOT_ENABLED;
    }
    if (buff == NULL)
    {
        return FR_INVALID_PARAMETER;
    }
    n = strlen(s_cwd);
    if ((size_t)len < (n + 1U))
    {
        return FR_NOT_ENOUGH_CORE;
    }
    memcpy(buff, s_cwd, n + 1U);
    return FR_OK;
}
