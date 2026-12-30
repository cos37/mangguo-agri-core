// LetterShell FatFs file commands (mkdir/touch/cat/read/write/append/pwd) and
// a small line-oriented text editor (edit).
//
// 设计取舍：
// - 命令在 shell 任务（prio 3、2048 字栈）里同步执行；不新建任务、不申请
//   mutex。FatFs R0.16 已开 FF_FS_REENTRANT=1，Board_Storage 持有唯一的 FATFS
//   对象；这些命令只由 shell 任务调用，编辑期间只改 RAM，只有 `save` 才写卡。
// - 编辑器容量固定（不用 malloc）：64 行 x 100 字节。打开时如果文件超过
//   容量/含二进制控制字节，直接拒绝编辑，避免 `save` 时把原文件截断。
// - 路径行为跟 FatFs FF_FS_RPATH=2：相对路径从 `cd` 设置的 cwd 开始，
//   `0:/...` 和 `/...` 是绝对路径。LFN=2（栈上缓冲）+ FF_CODE_PAGE=437：
//   长 ASCII 文件名可用，非 ASCII 名受 OEM 代码页限制。
// - 未挂载/卡未就绪时所有命令先返回清晰错误，不进入 SDIO 超时循环。
// - 输出不走 shellPrint（其 128 字节缓冲在长路径下会截断），统一用本文件的
//   Fs_Printf（320 字节栈缓冲 + shell->write），与 shell 的 TX DMA 路径一致。
#include "Board_ShellFs.h"
#include "Board_Shell.h"
#include "Board_Storage.h"
#include "Board_Sd.h"
#include "ff.h"
#include "shell.h"
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FS_EDIT_PATH_MAX        128U   // 含结尾 NUL
#define FS_EDIT_INPUT_MAX       128U   // 含结尾 NUL；最长输入 127 字节
#define FS_EDIT_CMD_MAX         192U   // write/append 文本拼接缓冲
#define FS_CAT_DEFAULT_MAX      2048U
#define FS_CAT_HARD_MAX         8192U
#define FS_IO_CHUNK             64U
#define FS_OUT_CHUNK            128U
#define FS_PRINT_BUF            320U

// 编辑器读行返回值。
#define EDIT_READ_OK            0
#define EDIT_READ_CANCEL        1
#define EDIT_READ_TOO_LONG      2
#define EDIT_READ_ERROR         3

typedef struct
{
    char data[FS_OUT_CHUNK];
    uint16_t len;
} Fs_Out_t;

// 编辑器工作区：放在 .bss，shell 任务栈留给 FatFs LFN 缓冲和 FIL 对象。
static char s_edit_lines[BOARD_SHELLFS_EDIT_MAX_LINES][BOARD_SHELLFS_EDIT_LINE_CHARS + 1U];
static char s_edit_path[FS_EDIT_PATH_MAX];
static char s_edit_cmd[FS_EDIT_INPUT_MAX];
static uint16_t s_edit_count = 0U;
static uint8_t s_edit_dirty = 0U;
static uint8_t s_edit_skip_lf = 0U;
// cat 与编辑器加载共用；两者不会同时运行（同一个 shell 任务）。
static uint8_t s_fs_io[FS_IO_CHUNK];

// ---------------------------------------------------------------------------
// 基础输出 / 错误文本
// ---------------------------------------------------------------------------

static void Fs_Printf(Shell *shell, const char *fmt, ...)
{
    char buf[FS_PRINT_BUF];
    va_list args;
    int len;

    if ((shell == NULL) || (shell->write == NULL))
    {
        return;
    }
    va_start(args, fmt);
    len = vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    if (len <= 0)
    {
        return;
    }
    if (len >= (int)sizeof(buf))
    {
        len = (int)sizeof(buf) - 1;
    }
    (void)shell->write(buf, (unsigned short)len);
}

static void Fs_WriteRaw(Shell *shell, const char *data, uint16_t len)
{
    if ((shell != NULL) && (shell->write != NULL) && (len > 0U))
    {
        (void)shell->write((char *)data, len);
    }
}

static const char *Fs_ResultName(FRESULT res)
{
    switch (res)
    {
        case FR_OK:
            return "OK";
        case FR_DISK_ERR:
            return "disk I/O error";
        case FR_INT_ERR:
            return "internal error";
        case FR_NOT_READY:
            return "drive not ready (card removed?)";
        case FR_NO_FILE:
            return "file not found";
        case FR_NO_PATH:
            return "path not found";
        case FR_INVALID_NAME:
            return "invalid path name";
        case FR_DENIED:
            return "access denied or disk full";
        case FR_EXIST:
            return "already exists";
        case FR_INVALID_OBJECT:
            return "invalid file object";
        case FR_WRITE_PROTECTED:
            return "write protected";
        case FR_INVALID_DRIVE:
            return "invalid drive";
        case FR_NOT_ENABLED:
            return "volume not mounted";
        case FR_NO_FILESYSTEM:
            return "no FAT filesystem";
        case FR_MKFS_ABORTED:
            return "format aborted";
        case FR_TIMEOUT:
            return "volume lock timeout";
        case FR_LOCKED:
            return "file locked";
        case FR_NOT_ENOUGH_CORE:
            return "LFN buffer/stack insufficient";
        case FR_TOO_MANY_OPEN_FILES:
            return "too many open files";
        case FR_INVALID_PARAMETER:
            return "invalid parameter";
        default:
            return "unknown error";
    }
}

static int Fs_IsDiskProblem(FRESULT res)
{
    return ((res == FR_DISK_ERR) || (res == FR_NOT_READY) ||
            (res == FR_NOT_ENABLED) || (res == FR_INVALID_DRIVE) ||
            (res == FR_NO_FILESYSTEM) || (res == FR_TIMEOUT)) ? 1 : 0;
}

static void Fs_PrintError(Shell *shell, const char *cmd, const char *action,
                          const char *path, FRESULT res)
{
    if (path != NULL)
    {
        Fs_Printf(shell, "%s: %s '%s' failed: res=%d (%s)\r\n",
                  cmd, action, path, (int)res, Fs_ResultName(res));
    }
    else
    {
        Fs_Printf(shell, "%s: %s failed: res=%d (%s)\r\n",
                  cmd, action, (int)res, Fs_ResultName(res));
    }
    if (Fs_IsDiskProblem(res))
    {
        Fs_Printf(shell, "%s: SD card/mount problem; check the card and run 'sdmount'\r\n", cmd);
    }
}

// 未挂载或卡未就绪时直接返回，避免 f_* 进入 SDIO 超时等待。
static int Fs_Ready(Shell *shell, const char *cmd)
{
    if (!Board_Storage_IsMounted())
    {
        Fs_Printf(shell, "%s: SD volume 0: is not mounted; insert a card and run 'sdmount'\r\n", cmd);
        return 0;
    }
    if (!Board_Sd_IsReady())
    {
        Fs_Printf(shell, "%s: SD card is not ready (removed?); re-insert and run 'sdmount'\r\n", cmd);
        return 0;
    }
    return 1;
}

// 把 argv[first..argc-1] 用单个空格拼成一行；返回 0 成功，-1 超出 out_size。
static int Fs_JoinArgs(int argc, char *argv[], int first, char *out, size_t out_size)
{
    size_t pos = 0U;
    int i;

    for (i = first; i < argc; i++)
    {
        size_t n = strlen(argv[i]);
        if (i > first)
        {
            if ((pos + 1U) >= out_size)
            {
                return -1;
            }
            out[pos++] = ' ';
        }
        if ((pos + n) >= out_size)
        {
            return -1;
        }
        memcpy(&out[pos], argv[i], n);
        pos += n;
    }
    out[pos] = '\0';
    return 0;
}

// FatFs 在磁盘满时 f_write 可能返回 FR_OK 但 bw < len，这里统一成 FR_DENIED。
static FRESULT Fs_WritePiece(FIL *file, const char *data, uint32_t len, uint32_t *total)
{
    UINT bw = 0U;
    FRESULT res;

    if (len == 0U)
    {
        return FR_OK;
    }
    res = f_write(file, data, (UINT)len, &bw);
    if (res != FR_OK)
    {
        return res;
    }
    if (bw != (UINT)len)
    {
        return FR_DENIED;
    }
    *total += len;
    return FR_OK;
}

static void Fs_OutFlush(Shell *shell, Fs_Out_t *out)
{
    if (out->len > 0U)
    {
        Fs_WriteRaw(shell, out->data, out->len);
        out->len = 0U;
    }
}

static void Fs_OutPut(Shell *shell, Fs_Out_t *out, char c)
{
    if (out->len >= FS_OUT_CHUNK)
    {
        Fs_OutFlush(shell, out);
    }
    out->data[out->len++] = c;
}

// ---------------------------------------------------------------------------
// mkdir / touch / pwd / cat / write / append
// ---------------------------------------------------------------------------

int Board_ShellFs_CmdMkdir(int argc, char *argv[])
{
    Shell *shell = Board_Shell_Get();
    const char *path;
    FRESULT res;

    if ((argc < 2) || (argv[1][0] == '\0'))
    {
        Fs_Printf(shell, "usage: mkdir <dir>  (relative to cwd or 0:/...)\r\n");
        return 0;
    }
    if (!Fs_Ready(shell, "mkdir"))
    {
        return 0;
    }
    path = argv[1];
    res = f_mkdir(path);
    if (res == FR_OK)
    {
        Fs_Printf(shell, "mkdir: '%s' created\r\n", path);
    }
    else
    {
        Fs_PrintError(shell, "mkdir", "create", path, res);
    }
    return 0;
}

int Board_ShellFs_CmdTouch(int argc, char *argv[])
{
    Shell *shell = Board_Shell_Get();
    const char *path;
    FILINFO info;
    FIL file;
    FRESULT res;

    if ((argc < 2) || (argv[1][0] == '\0'))
    {
        Fs_Printf(shell, "usage: touch <file>  (empty file; existing content is kept)\r\n");
        return 0;
    }
    if (!Fs_Ready(shell, "touch"))
    {
        return 0;
    }
    path = argv[1];
    res = f_stat(path, &info);
    if (res == FR_OK)
    {
        if ((info.fattrib & AM_DIR) != 0U)
        {
            Fs_Printf(shell, "touch: '%s' is a directory\r\n", path);
            return 0;
        }
        Fs_Printf(shell, "touch: '%s' already exists (%lu byte(s)); unchanged\r\n",
                  path, (unsigned long)info.fsize);
        return 0;
    }
    if (res != FR_NO_FILE)
    {
        Fs_PrintError(shell, "touch", "stat", path, res);
        return 0;
    }

    res = f_open(&file, path, FA_CREATE_NEW | FA_WRITE);
    if (res == FR_OK)
    {
        res = f_close(&file);
        if (res == FR_OK)
        {
            Fs_Printf(shell, "touch: '%s' created (0 byte(s))\r\n", path);
        }
        else
        {
            Fs_PrintError(shell, "touch", "close", path, res);
        }
    }
    else
    {
        Fs_PrintError(shell, "touch", "create", path, res);
    }
    return 0;
}

int Board_ShellFs_CmdPwd(int argc, char *argv[])
{
    Shell *shell = Board_Shell_Get();
    char cwd[128];
    FRESULT res;

    (void)argc;
    (void)argv;
    if (!Fs_Ready(shell, "pwd"))
    {
        return 0;
    }
    res = f_getcwd(cwd, (UINT)sizeof(cwd));
    if (res == FR_OK)
    {
        Fs_Printf(shell, "pwd: 0:%s\r\n", cwd);
    }
    else
    {
        Fs_PrintError(shell, "pwd", "get cwd", NULL, res);
    }
    return 0;
}

int Board_ShellFs_CmdCat(int argc, char *argv[])
{
    Shell *shell = Board_Shell_Get();
    const char *path;
    uint32_t limit = FS_CAT_DEFAULT_MAX;
    FILINFO info;
    FIL file;
    FRESULT res;
    Fs_Out_t out;
    uint32_t to_read;
    uint32_t shown = 0U;
    uint32_t i;
    uint8_t skip_lf = 0U;
    uint8_t last_was_newline = 0U;
    uint8_t any_out = 0U;

    if ((argc < 2) || (argv[1][0] == '\0'))
    {
        Fs_Printf(shell, "usage: cat <file> [max_bytes]  (default %u, cap %u)\r\n",
                  (unsigned)FS_CAT_DEFAULT_MAX, (unsigned)FS_CAT_HARD_MAX);
        return 0;
    }
    if (argc > 2)
    {
        char *end = NULL;
        unsigned long value = strtoul(argv[2], &end, 0);
        if ((end == argv[2]) || (*end != '\0') || (value == 0UL) || (value > 1000000UL))
        {
            Fs_Printf(shell, "cat: invalid max '%s' (expected 1..%u)\r\n",
                      argv[2], (unsigned)FS_CAT_HARD_MAX);
            return 0;
        }
        limit = (value > FS_CAT_HARD_MAX) ? FS_CAT_HARD_MAX : (uint32_t)value;
    }
    if (!Fs_Ready(shell, "cat"))
    {
        return 0;
    }
    path = argv[1];
    res = f_stat(path, &info);
    if (res != FR_OK)
    {
        Fs_PrintError(shell, "cat", "stat", path, res);
        return 0;
    }
    if ((info.fattrib & AM_DIR) != 0U)
    {
        Fs_Printf(shell, "cat: '%s' is a directory\r\n", path);
        return 0;
    }
    if (info.fsize == 0U)
    {
        Fs_Printf(shell, "cat: '%s' is empty (0 byte(s))\r\n", path);
        return 0;
    }

    res = f_open(&file, path, FA_READ);
    if (res != FR_OK)
    {
        Fs_PrintError(shell, "cat", "open", path, res);
        return 0;
    }

    to_read = ((uint32_t)info.fsize > limit) ? limit : (uint32_t)info.fsize;
    out.len = 0U;
    while (shown < to_read)
    {
        uint32_t want = to_read - shown;
        UINT br = 0U;

        if (want > FS_IO_CHUNK)
        {
            want = FS_IO_CHUNK;
        }
        res = f_read(&file, s_fs_io, (UINT)want, &br);
        if (res != FR_OK)
        {
            break;
        }
        if (br == 0U)
        {
            break;
        }
        for (i = 0U; i < (uint32_t)br; i++)
        {
            uint8_t c = s_fs_io[i];
            if (skip_lf != 0U)
            {
                skip_lf = 0U;
                if (c == '\n')
                {
                    continue; // CRLF 只输出一次换行
                }
            }
            if (c == '\r')
            {
                Fs_OutPut(shell, &out, '\r');
                Fs_OutPut(shell, &out, '\n');
                last_was_newline = 1U;
                any_out = 1U;
                skip_lf = 1U;
            }
            else if (c == '\n')
            {
                Fs_OutPut(shell, &out, '\r');
                Fs_OutPut(shell, &out, '\n');
                last_was_newline = 1U;
                any_out = 1U;
            }
            else
            {
                last_was_newline = 0U;
                any_out = 1U;
                if ((c == '\t') || ((c >= 0x20U) && (c != 0x7FU)))
                {
                    Fs_OutPut(shell, &out, (char)c);
                }
                else
                {
                    Fs_OutPut(shell, &out, '.');
                }
            }
        }
        shown += (uint32_t)br;
        if (br < want)
        {
            break;
        }
    }
    if ((any_out != 0U) && (last_was_newline == 0U))
    {
        Fs_OutPut(shell, &out, '\r');
        Fs_OutPut(shell, &out, '\n');
    }
    Fs_OutFlush(shell, &out);
    {
        FRESULT close_res = f_close(&file);
        if (res != FR_OK)
        {
            Fs_PrintError(shell, "cat", "read", path, res);
            return 0;
        }
        if (close_res != FR_OK)
        {
            Fs_PrintError(shell, "cat", "close", path, close_res);
            return 0;
        }
    }
    if ((uint32_t)info.fsize > shown)
    {
        Fs_Printf(shell,
                  "cat: '%s' is %lu byte(s); shown %lu (limit %lu; use 'cat <file> <max>', cap %u)\r\n",
                  path, (unsigned long)info.fsize, (unsigned long)shown,
                  (unsigned long)limit, (unsigned)FS_CAT_HARD_MAX);
    }
    return 0;
}

int Board_ShellFs_CmdWrite(int argc, char *argv[])
{
    Shell *shell = Board_Shell_Get();
    const char *path;
    char text[FS_EDIT_CMD_MAX];
    FILINFO info;
    FIL file;
    FRESULT res;
    uint32_t text_len;
    uint32_t total = 0U;
    uint8_t existed = 0U;

    if ((argc < 2) || (argv[1][0] == '\0'))
    {
        Fs_Printf(shell, "usage: write <file> [text...]  (overwrite; text gets CRLF)\r\n");
        return 0;
    }
    if (Fs_JoinArgs(argc, argv, 2, text, sizeof(text)) != 0)
    {
        Fs_Printf(shell, "write: text too long (max %u chars); use 'edit <file>'\r\n",
                  (unsigned)(sizeof(text) - 1U));
        return 0;
    }
    if (!Fs_Ready(shell, "write"))
    {
        return 0;
    }
    path = argv[1];
    res = f_stat(path, &info);
    if (res == FR_OK)
    {
        if ((info.fattrib & AM_DIR) != 0U)
        {
            Fs_Printf(shell, "write: '%s' is a directory\r\n", path);
            return 0;
        }
        existed = 1U;
    }
    else if (res != FR_NO_FILE)
    {
        Fs_PrintError(shell, "write", "stat", path, res);
        return 0;
    }

    text_len = (uint32_t)strlen(text);
    res = f_open(&file, path, FA_CREATE_ALWAYS | FA_WRITE);
    if (res != FR_OK)
    {
        Fs_PrintError(shell, "write", "open", path, res);
        return 0;
    }
    if (text_len > 0U)
    {
        res = Fs_WritePiece(&file, text, text_len, &total);
        if (res == FR_OK)
        {
            res = Fs_WritePiece(&file, "\r\n", 2U, &total);
        }
    }
    if (res == FR_OK)
    {
        res = f_sync(&file);
    }
    if (res != FR_OK)
    {
        (void)f_close(&file);
        Fs_PrintError(shell, "write", "store", path, res);
        Fs_Printf(shell, "write: '%s' may be partial/truncated now; check free space\r\n", path);
        return 0;
    }
    res = f_close(&file);
    if (res != FR_OK)
    {
        Fs_PrintError(shell, "write", "close", path, res);
        return 0;
    }
    if (text_len == 0U)
    {
        Fs_Printf(shell, "write: '%s' %s, empty (0 byte(s))\r\n",
                  path, (existed != 0U) ? "truncated" : "created");
    }
    else
    {
        Fs_Printf(shell, "write: '%s' %s, %lu byte(s) (text + CRLF)\r\n",
                  path, (existed != 0U) ? "overwritten" : "created", (unsigned long)total);
    }
    return 0;
}

int Board_ShellFs_CmdAppend(int argc, char *argv[])
{
    Shell *shell = Board_Shell_Get();
    const char *path;
    char text[FS_EDIT_CMD_MAX];
    FILINFO info;
    FIL file;
    FRESULT res;
    uint32_t text_len;
    uint32_t old_size = 0U;
    uint32_t added = 0U;
    uint8_t existed = 0U;
    uint8_t last = 0U;

    if ((argc < 2) || (argv[1][0] == '\0'))
    {
        Fs_Printf(shell, "usage: append <file> [text...]  (append a CRLF-terminated line)\r\n");
        return 0;
    }
    if (Fs_JoinArgs(argc, argv, 2, text, sizeof(text)) != 0)
    {
        Fs_Printf(shell, "append: text too long (max %u chars); use 'edit <file>'\r\n",
                  (unsigned)(sizeof(text) - 1U));
        return 0;
    }
    if (!Fs_Ready(shell, "append"))
    {
        return 0;
    }
    path = argv[1];
    res = f_stat(path, &info);
    if (res == FR_OK)
    {
        if ((info.fattrib & AM_DIR) != 0U)
        {
            Fs_Printf(shell, "append: '%s' is a directory\r\n", path);
            return 0;
        }
        existed = 1U;
    }
    else if (res != FR_NO_FILE)
    {
        Fs_PrintError(shell, "append", "stat", path, res);
        return 0;
    }

    // FA_OPEN_APPEND 把读写指针放到文件末尾；用打开后的实际位置作为旧大小，
    // 避免 f_stat 与 f_open 之间别的任务（如日志）改过文件时覆盖已有内容。
    res = f_open(&file, path, FA_OPEN_APPEND | FA_READ | FA_WRITE);
    if (res != FR_OK)
    {
        Fs_PrintError(shell, "append", "open", path, res);
        return 0;
    }
    old_size = (uint32_t)f_tell(&file);
    if (old_size > 0U)
    {
        UINT br = 0U;

        // 先看原文件末尾：没有换行就先补 CRLF，避免新行粘到旧行上。
        res = f_lseek(&file, (FSIZE_t)(old_size - 1U));
        if (res == FR_OK)
        {
            res = f_read(&file, &last, 1U, &br);
            if ((res == FR_OK) && (br != 1U))
            {
                res = FR_INT_ERR;
            }
        }
        if (res == FR_OK)
        {
            res = f_lseek(&file, (FSIZE_t)old_size);
        }
        if (res != FR_OK)
        {
            (void)f_close(&file);
            Fs_PrintError(shell, "append", "seek/read", path, res);
            return 0;
        }
    }

    if ((old_size > 0U) && (last != '\r') && (last != '\n'))
    {
        res = Fs_WritePiece(&file, "\r\n", 2U, &added);
    }
    else
    {
        res = FR_OK;
    }
    text_len = (uint32_t)strlen(text);
    if (res == FR_OK)
    {
        res = Fs_WritePiece(&file, text, text_len, &added);
    }
    if (res == FR_OK)
    {
        res = Fs_WritePiece(&file, "\r\n", 2U, &added);
    }
    if (res == FR_OK)
    {
        res = f_sync(&file);
    }
    if (res != FR_OK)
    {
        (void)f_close(&file);
        Fs_PrintError(shell, "append", "store", path, res);
        Fs_Printf(shell,
                  "append: '%s' may be partial; original %lu byte(s) are not overwritten\r\n",
                  path, (unsigned long)old_size);
        return 0;
    }
    res = f_close(&file);
    if (res != FR_OK)
    {
        Fs_PrintError(shell, "append", "close", path, res);
        return 0;
    }
    Fs_Printf(shell, "append: '%s' %s, +%lu byte(s), now %lu byte(s)\r\n",
              path, (existed != 0U) ? "appended" : "created",
              (unsigned long)added, (unsigned long)(old_size + added));
    return 0;
}

// ---------------------------------------------------------------------------
// 文本编辑器（edit <file>）
// ---------------------------------------------------------------------------

static void Edit_ShowHelp(Shell *shell)
{
    Fs_Printf(shell, "edit commands (line numbers are 1-based):\r\n");
    Fs_Printf(shell, "  show | list                show buffer with line numbers\r\n");
    Fs_Printf(shell, "  append <text> | add        append a line (no text = blank line)\r\n");
    Fs_Printf(shell, "  insert <n> <text>          insert before line n (n=lines+1 appends)\r\n");
    Fs_Printf(shell, "  set <n> <text> | replace   replace line n (no text clears the line)\r\n");
    Fs_Printf(shell, "  del <n> | delete           delete line n\r\n");
    Fs_Printf(shell, "  save | wq                  write to file / write then quit\r\n");
    Fs_Printf(shell, "  quit | exit | cancel       leave; unsaved changes are discarded\r\n");
    Fs_Printf(shell, "  help | ?                   this help (Ctrl+C cancels input line)\r\n");
    Fs_Printf(shell, "buffer: %u lines x %u chars; prompt 'edit*> ' = unsaved changes\r\n",
              (unsigned)BOARD_SHELLFS_EDIT_MAX_LINES,
              (unsigned)BOARD_SHELLFS_EDIT_LINE_CHARS);
}

// 读取文件到 s_edit_lines。返回 0 成功，-1 失败（已打印原因，文件未改动）。
// 支持 CRLF/LF/CR；仅当文件放得下 64x100 且不含二进制控制字节时才接受。
static int Edit_Load(Shell *shell)
{
    FIL file;
    FRESULT res;
    uint16_t len = 0U;
    uint8_t pending_cr = 0U;

    s_edit_count = 0U;
    s_edit_dirty = 0U;

    res = f_open(&file, s_edit_path, FA_READ);
    if (res != FR_OK)
    {
        Fs_PrintError(shell, "edit", "open", s_edit_path, res);
        return -1;
    }

    for (;;)
    {
        UINT br = 0U;
        uint32_t i;

        res = f_read(&file, s_fs_io, FS_IO_CHUNK, &br);
        if (res != FR_OK)
        {
            (void)f_close(&file);
            Fs_PrintError(shell, "edit", "read", s_edit_path, res);
            return -1;
        }
        if (br == 0U)
        {
            break;
        }
        for (i = 0U; i < (uint32_t)br; i++)
        {
            uint8_t c = s_fs_io[i];

            if (pending_cr != 0U)
            {
                pending_cr = 0U;
                if (c == '\n')
                {
                    continue; // CRLF 只算一次换行
                }
            }
            if ((c == '\r') || (c == '\n'))
            {
                if (s_edit_count >= BOARD_SHELLFS_EDIT_MAX_LINES)
                {
                    Fs_Printf(shell,
                              "edit: file has more than %u lines; editor holds %u lines x %u chars\r\n",
                              (unsigned)BOARD_SHELLFS_EDIT_MAX_LINES,
                              (unsigned)BOARD_SHELLFS_EDIT_MAX_LINES,
                              (unsigned)BOARD_SHELLFS_EDIT_LINE_CHARS);
                    (void)f_close(&file);
                    return -1;
                }
                s_edit_lines[s_edit_count][len] = '\0';
                s_edit_count++;
                len = 0U;
                if (c == '\r')
                {
                    pending_cr = 1U;
                }
                continue;
            }
            if ((c < 0x20U) && (c != '\t'))
            {
                // NUL 或其它控制字节：拒绝编辑，避免 show 把 ESC 等发到终端。
                Fs_Printf(shell, "edit: '%s' contains binary/control bytes; not loaded (use 'cat')\r\n",
                          s_edit_path);
                (void)f_close(&file);
                return -1;
            }
            if (c == 0x7FU)
            {
                Fs_Printf(shell, "edit: '%s' contains binary/control bytes; not loaded (use 'cat')\r\n",
                          s_edit_path);
                (void)f_close(&file);
                return -1;
            }
            if (s_edit_count >= BOARD_SHELLFS_EDIT_MAX_LINES)
            {
                Fs_Printf(shell,
                          "edit: file has more than %u lines; editor holds %u lines x %u chars\r\n",
                          (unsigned)BOARD_SHELLFS_EDIT_MAX_LINES,
                          (unsigned)BOARD_SHELLFS_EDIT_MAX_LINES,
                          (unsigned)BOARD_SHELLFS_EDIT_LINE_CHARS);
                (void)f_close(&file);
                return -1;
            }
            if (len >= BOARD_SHELLFS_EDIT_LINE_CHARS)
            {
                Fs_Printf(shell,
                          "edit: line %lu is longer than %u chars; editor holds %u lines x %u chars\r\n",
                          (unsigned long)((uint32_t)s_edit_count + 1U),
                          (unsigned)BOARD_SHELLFS_EDIT_LINE_CHARS,
                          (unsigned)BOARD_SHELLFS_EDIT_MAX_LINES,
                          (unsigned)BOARD_SHELLFS_EDIT_LINE_CHARS);
                (void)f_close(&file);
                return -1;
            }
            s_edit_lines[s_edit_count][len] = (char)c;
            len++;
        }
    }

    if (len > 0U)
    {
        if (s_edit_count >= BOARD_SHELLFS_EDIT_MAX_LINES)
        {
            Fs_Printf(shell,
                      "edit: file has more than %u lines; editor holds %u lines x %u chars\r\n",
                      (unsigned)BOARD_SHELLFS_EDIT_MAX_LINES,
                      (unsigned)BOARD_SHELLFS_EDIT_MAX_LINES,
                      (unsigned)BOARD_SHELLFS_EDIT_LINE_CHARS);
            (void)f_close(&file);
            return -1;
        }
        s_edit_lines[s_edit_count][len] = '\0';
        s_edit_count++;
    }

    res = f_close(&file);
    if (res != FR_OK)
    {
        Fs_PrintError(shell, "edit", "close", s_edit_path, res);
        return -1;
    }
    return 0;
}

// 把缓冲区按 CRLF 行尾写回文件；只有这里会动 FatFs。
static int Edit_Save(Shell *shell)
{
    FIL file;
    FRESULT res;
    uint32_t total = 0U;
    uint16_t i;

    res = f_open(&file, s_edit_path, FA_CREATE_ALWAYS | FA_WRITE);
    if (res != FR_OK)
    {
        Fs_PrintError(shell, "edit", "save open", s_edit_path, res);
        Fs_Printf(shell, "edit: buffer kept in RAM (%u line(s)); fix SD card/mount and retry 'save'\r\n",
                  (unsigned)s_edit_count);
        return -1;
    }
    for (i = 0U; i < s_edit_count; i++)
    {
        uint32_t len = (uint32_t)strlen(s_edit_lines[i]);
        res = Fs_WritePiece(&file, s_edit_lines[i], len, &total);
        if (res != FR_OK)
        {
            break;
        }
        res = Fs_WritePiece(&file, "\r\n", 2U, &total);
        if (res != FR_OK)
        {
            break;
        }
    }
    if (res == FR_OK)
    {
        res = f_sync(&file);
    }
    if (res == FR_OK)
    {
        res = f_close(&file);
    }
    else
    {
        (void)f_close(&file);
    }
    if (res != FR_OK)
    {
        Fs_PrintError(shell, "edit", "save", s_edit_path, res);
        Fs_Printf(shell,
                  "edit: buffer kept in RAM (%u line(s)); target may be partial, retry 'save'\r\n",
                  (unsigned)s_edit_count);
        return -1;
    }
    s_edit_dirty = 0U;
    Fs_Printf(shell, "edit: saved %u line(s), %lu byte(s) to '%s'\r\n",
              (unsigned)s_edit_count, (unsigned long)total, s_edit_path);
    return 0;
}

// 编辑器专用读行：回显、退格、Ctrl+C 取消、忽略 ESC 序列/Tab；CR 或 LF 结束。
static int Edit_ReadLine(Shell *shell, char *buf, uint16_t size)
{
    uint16_t len = 0U;
    uint8_t overflow = 0U;
    uint8_t esc = 0U;

    for (;;)
    {
        char c;

        if ((shell == NULL) || (shell->read == NULL) || (shell->read(&c, 1U) != 1))
        {
            return EDIT_READ_ERROR;
        }
        if (s_edit_skip_lf != 0U)
        {
            s_edit_skip_lf = 0U;
            if (c == '\n')
            {
                continue;
            }
        }
        if (esc != 0U)
        {
            if (esc == 1U)
            {
                esc = ((c == '[') || (c == 'O')) ? 2U : 0U;
            }
            else if ((c >= 0x40) && (c <= 0x7E))
            {
                esc = 0U; // CSI/SS3 结束字节
            }
            continue;
        }
        if (c == 0x1B)
        {
            esc = 1U;
            continue;
        }
        if ((c == '\r') || (c == '\n'))
        {
            if (c == '\r')
            {
                s_edit_skip_lf = 1U;
            }
            Fs_WriteRaw(shell, "\r\n", 2U);
            buf[len] = '\0';
            return (overflow != 0U) ? EDIT_READ_TOO_LONG : EDIT_READ_OK;
        }
        if (c == 0x03)
        {
            Fs_WriteRaw(shell, "^C\r\n", 4U);
            buf[len] = '\0';
            return EDIT_READ_CANCEL;
        }
        if ((c == 0x08) || (c == 0x7F))
        {
            if (len > 0U)
            {
                len--;
                Fs_WriteRaw(shell, "\b \b", 3U);
            }
            continue;
        }
        if (c == '\t')
        {
            continue;
        }
        if ((unsigned char)c < 0x20U)
        {
            continue;
        }
        if (len < (uint16_t)(size - 1U))
        {
            buf[len] = c;
            len++;
            Fs_WriteRaw(shell, &c, 1U);
        }
        else
        {
            overflow = 1U;
        }
    }
}

static const char *Edit_SkipSpaces(const char *p)
{
    while (*p == ' ')
    {
        p++;
    }
    return p;
}

// 解析行号：允许前导空格；行号后必须结束/空格/文本，空格只跳过一个，
// 这样 `set 3   text` 的文本会保留前导空格 "  text"。rest 返回文本起点。
static int Edit_ParseNumber(const char *text, const char **rest, uint32_t *value)
{
    const char *p = Edit_SkipSpaces(text);
    uint32_t v = 0U;
    uint32_t digits = 0U;

    while ((*p >= '0') && (*p <= '9'))
    {
        if (v > 100000U)
        {
            return -1;
        }
        v = (v * 10U) + (uint32_t)(*p - '0');
        p++;
        digits++;
    }
    if (digits == 0U)
    {
        return -1;
    }
    if ((*p != '\0') && (*p != ' '))
    {
        return -1;
    }
    if (*p == ' ')
    {
        p++;
    }
    *rest = p;
    *value = v;
    return 0;
}

static void Edit_Show(Shell *shell)
{
    uint16_t i;

    Fs_Printf(shell, "edit: %u line(s)%s\r\n", (unsigned)s_edit_count,
              (s_edit_dirty != 0U) ? " [modified]" : "");
    if (s_edit_count == 0U)
    {
        Fs_Printf(shell, "  (empty buffer)\r\n");
        return;
    }
    for (i = 0U; i < s_edit_count; i++)
    {
        Fs_Printf(shell, "%2u: %s\r\n", (unsigned)(i + 1U), s_edit_lines[i]);
    }
}

int Board_ShellFs_CmdEdit(int argc, char *argv[])
{
    Shell *shell = Board_Shell_Get();
    const char *path;
    FILINFO info;
    FRESULT res;
    uint32_t orig_size = 0U;

    if ((argc < 2) || (argv[1][0] == '\0'))
    {
        Fs_Printf(shell, "usage: edit <file>  (creates the file on 'save' if missing)\r\n");
        return 0;
    }
    if (strlen(argv[1]) >= sizeof(s_edit_path))
    {
        Fs_Printf(shell, "edit: path too long (max %u chars)\r\n",
                  (unsigned)(sizeof(s_edit_path) - 1U));
        return 0;
    }
    if (!Fs_Ready(shell, "edit"))
    {
        return 0;
    }
    path = argv[1];
    memcpy(s_edit_path, path, strlen(path) + 1U);

    res = f_stat(s_edit_path, &info);
    if (res == FR_OK)
    {
        if ((info.fattrib & AM_DIR) != 0U)
        {
            Fs_Printf(shell, "edit: '%s' is a directory\r\n", s_edit_path);
            return 0;
        }
        orig_size = (uint32_t)info.fsize;
        if (Edit_Load(shell) != 0)
        {
            return 0;
        }
        Fs_Printf(shell, "edit: '%s' loaded: %u line(s), %lu byte(s)\r\n",
                  s_edit_path, (unsigned)s_edit_count, (unsigned long)orig_size);
    }
    else if (res == FR_NO_FILE)
    {
        s_edit_count = 0U;
        s_edit_dirty = 0U;
        Fs_Printf(shell, "edit: new file '%s' (buffer empty; created on 'save')\r\n", s_edit_path);
    }
    else
    {
        Fs_PrintError(shell, "edit", "stat", s_edit_path, res);
        return 0;
    }

    Fs_Printf(shell, "edit cmds: show | append <text> | insert <n> <text> | set <n> <text> | del <n> | save | quit\r\n");
    Fs_Printf(shell, "edit: 'help' for details; prompt 'edit*> ' = unsaved changes\r\n");
    s_edit_skip_lf = 1U; // 吞掉提交 `edit <file>` 的 CRLF 里剩余的 LF

    for (;;)
    {
        char *p;
        char *cmd;
        const char *text;
        uint32_t number;
        size_t text_len;
        int rc;

        if (s_edit_dirty != 0U)
        {
            Fs_WriteRaw(shell, "edit*> ", 7U);
        }
        else
        {
            Fs_WriteRaw(shell, "edit> ", 6U);
        }
        rc = Edit_ReadLine(shell, s_edit_cmd, (uint16_t)sizeof(s_edit_cmd));
        if (rc == EDIT_READ_CANCEL)
        {
            continue;
        }
        if (rc == EDIT_READ_TOO_LONG)
        {
            Fs_Printf(shell, "edit: input too long (max %u chars), ignored\r\n",
                      (unsigned)(sizeof(s_edit_cmd) - 1U));
            continue;
        }
        if (rc != EDIT_READ_OK)
        {
            Fs_Printf(shell, "edit: input error, leaving editor\r\n");
            s_edit_count = 0U;
            s_edit_dirty = 0U;
            return 0;
        }

        // 命令名到第一个空格；之后的文本原样保留（只跳过一个分隔空格）。
        p = s_edit_cmd;
        while (*p == ' ')
        {
            p++;
        }
        if (*p == '\0')
        {
            continue;
        }
        cmd = p;
        while ((*p != '\0') && (*p != ' '))
        {
            p++;
        }
        if (*p == ' ')
        {
            *p = '\0';
            p++;
        }
        text = p;

        if ((strcmp(cmd, "show") == 0) || (strcmp(cmd, "list") == 0) ||
            (strcmp(cmd, "ls") == 0))
        {
            Edit_Show(shell);
        }
        else if ((strcmp(cmd, "append") == 0) || (strcmp(cmd, "add") == 0) ||
                 (strcmp(cmd, "a") == 0))
        {
            text_len = strlen(text);
            if (s_edit_count >= BOARD_SHELLFS_EDIT_MAX_LINES)
            {
                Fs_Printf(shell, "edit: buffer full (%u lines); delete a line or save/quit\r\n",
                          (unsigned)BOARD_SHELLFS_EDIT_MAX_LINES);
            }
            else if (text_len > BOARD_SHELLFS_EDIT_LINE_CHARS)
            {
                Fs_Printf(shell, "edit: text too long (%u chars); max %u chars per line\r\n",
                          (unsigned)text_len, (unsigned)BOARD_SHELLFS_EDIT_LINE_CHARS);
            }
            else
            {
                memcpy(s_edit_lines[s_edit_count], text, text_len + 1U);
                s_edit_count++;
                s_edit_dirty = 1U;
                Fs_Printf(shell, "edit: appended line %u (%u char(s); unsaved)\r\n",
                          (unsigned)s_edit_count, (unsigned)text_len);
            }
        }
        else if ((strcmp(cmd, "insert") == 0) || (strcmp(cmd, "i") == 0))
        {
            if (Edit_ParseNumber(text, &text, &number) != 0)
            {
                Fs_Printf(shell, "edit: usage: insert <n> <text>\r\n");
                continue;
            }
            if ((number < 1U) || (number > ((uint32_t)s_edit_count + 1U)))
            {
                Fs_Printf(shell, "edit: insert line must be 1..%u\r\n",
                          (unsigned)((uint32_t)s_edit_count + 1U));
                continue;
            }
            text_len = strlen(text);
            if (s_edit_count >= BOARD_SHELLFS_EDIT_MAX_LINES)
            {
                Fs_Printf(shell, "edit: buffer full (%u lines); delete a line or save/quit\r\n",
                          (unsigned)BOARD_SHELLFS_EDIT_MAX_LINES);
                continue;
            }
            if (text_len > BOARD_SHELLFS_EDIT_LINE_CHARS)
            {
                Fs_Printf(shell, "edit: text too long (%u chars); max %u chars per line\r\n",
                          (unsigned)text_len, (unsigned)BOARD_SHELLFS_EDIT_LINE_CHARS);
                continue;
            }
            {
                uint16_t idx = (uint16_t)(number - 1U);
                if (s_edit_count > idx)
                {
                    memmove(&s_edit_lines[idx + 1U], &s_edit_lines[idx],
                            (size_t)(s_edit_count - idx) * sizeof(s_edit_lines[0]));
                }
                memcpy(s_edit_lines[idx], text, text_len + 1U);
                s_edit_count++;
            }
            s_edit_dirty = 1U;
            Fs_Printf(shell, "edit: inserted at line %lu (%u char(s); unsaved)\r\n",
                      (unsigned long)number, (unsigned)text_len);
        }
        else if ((strcmp(cmd, "set") == 0) || (strcmp(cmd, "replace") == 0) ||
                 (strcmp(cmd, "r") == 0))
        {
            if (Edit_ParseNumber(text, &text, &number) != 0)
            {
                Fs_Printf(shell, "edit: usage: set <n> <text>\r\n");
                continue;
            }
            if ((number < 1U) || (number > (uint32_t)s_edit_count))
            {
                Fs_Printf(shell, "edit: set line must be 1..%u\r\n", (unsigned)s_edit_count);
                continue;
            }
            text_len = strlen(text);
            if (text_len > BOARD_SHELLFS_EDIT_LINE_CHARS)
            {
                Fs_Printf(shell, "edit: text too long (%u chars); max %u chars per line\r\n",
                          (unsigned)text_len, (unsigned)BOARD_SHELLFS_EDIT_LINE_CHARS);
                continue;
            }
            memcpy(s_edit_lines[number - 1U], text, text_len + 1U);
            s_edit_dirty = 1U;
            Fs_Printf(shell, "edit: line %lu updated (%u char(s); unsaved)\r\n",
                      (unsigned long)number, (unsigned)text_len);
        }
        else if ((strcmp(cmd, "del") == 0) || (strcmp(cmd, "delete") == 0) ||
                 (strcmp(cmd, "d") == 0))
        {
            if (Edit_ParseNumber(text, &text, &number) != 0)
            {
                Fs_Printf(shell, "edit: usage: del <n>\r\n");
                continue;
            }
            if ((number < 1U) || (number > (uint32_t)s_edit_count))
            {
                Fs_Printf(shell, "edit: del line must be 1..%u\r\n", (unsigned)s_edit_count);
                continue;
            }
            {
                uint16_t idx = (uint16_t)(number - 1U);
                if ((uint32_t)(idx + 1U) < (uint32_t)s_edit_count)
                {
                    memmove(&s_edit_lines[idx], &s_edit_lines[idx + 1U],
                            (size_t)(s_edit_count - idx - 1U) * sizeof(s_edit_lines[0]));
                }
                s_edit_count--;
                s_edit_lines[s_edit_count][0] = '\0';
            }
            s_edit_dirty = 1U;
            Fs_Printf(shell, "edit: deleted line %lu (%u line(s) left; unsaved)\r\n",
                      (unsigned long)number, (unsigned)s_edit_count);
        }
        else if ((strcmp(cmd, "save") == 0) || (strcmp(cmd, "s") == 0))
        {
            (void)Edit_Save(shell);
        }
        else if ((strcmp(cmd, "wq") == 0) || (strcmp(cmd, "savequit") == 0))
        {
            if (Edit_Save(shell) == 0)
            {
                Fs_Printf(shell, "edit: saved and quit\r\n");
                s_edit_count = 0U;
                s_edit_dirty = 0U;
                return 0;
            }
        }
        else if ((strcmp(cmd, "quit") == 0) || (strcmp(cmd, "exit") == 0) ||
                 (strcmp(cmd, "q") == 0) || (strcmp(cmd, "cancel") == 0))
        {
            if (s_edit_dirty != 0U)
            {
                Fs_Printf(shell, "edit: quit, unsaved changes discarded; '%s' unchanged on disk\r\n",
                          s_edit_path);
            }
            else
            {
                Fs_Printf(shell, "edit: quit\r\n");
            }
            s_edit_count = 0U;
            s_edit_dirty = 0U;
            return 0;
        }
        else if ((strcmp(cmd, "help") == 0) || (strcmp(cmd, "?") == 0))
        {
            Edit_ShowHelp(shell);
        }
        else
        {
            Fs_Printf(shell, "edit: unknown command '%s' (try 'help')\r\n", cmd);
        }
    }
}

// ---------------------------------------------------------------------------
// LetterShell 命令注册（argc/argv 风格必须用 SHELL_TYPE_CMD_MAIN）
// ---------------------------------------------------------------------------

SHELL_EXPORT_CMD(
    SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
    mkdir, Board_ShellFs_CmdMkdir, create a FatFs directory: mkdir <dir>);
SHELL_EXPORT_CMD(
    SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
    touch, Board_ShellFs_CmdTouch, create an empty file without touching existing content: touch <file>);
SHELL_EXPORT_CMD(
    SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
    cat, Board_ShellFs_CmdCat, display a text file (bounded): cat <file> [max_bytes]);
SHELL_EXPORT_CMD(
    SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
    read, Board_ShellFs_CmdCat, alias of cat: read <file> [max_bytes]);
SHELL_EXPORT_CMD(
    SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
    write, Board_ShellFs_CmdWrite, overwrite a text file (text + CRLF): write <file> [text...]);
SHELL_EXPORT_CMD(
    SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
    append, Board_ShellFs_CmdAppend, append a CRLF-terminated line: append <file> [text...]);
SHELL_EXPORT_CMD(
    SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
    pwd, Board_ShellFs_CmdPwd, show the FatFs current directory);
SHELL_EXPORT_CMD(
    SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
    edit, Board_ShellFs_CmdEdit, line editor: edit <file> (show/append/insert/set/del/save/quit));
