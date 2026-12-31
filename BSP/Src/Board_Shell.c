// LetterShell port on USART1 plus a few SD/FatFs diagnostic commands.
#include "Board_Shell.h"
#include "Board_Console.h"
#include "Board_Storage.h"
#include "Board_Sd.h"
#include "sdio.h"
#include "shell.h"
#include "ff.h"
#include "FreeRTOS.h"
#include "task.h"
#include <string.h>

static Shell s_shell;
// LetterShell splits this buffer into (SHELL_HISTORY_MAX_NUMBER + 1) = 6 parts,
// so 1024 bytes gives a 170-byte command line (~169 chars). The extra room lets
// `write`/`append` carry quoted text and lets `edit <file>` take long LFN paths.
static char s_shell_buffer[1024];

void Board_Shell_Init(void)
{
    s_shell.write = Board_Console_Write;
    s_shell.read = Board_Console_Read;
    shellInit(&s_shell, s_shell_buffer, sizeof(s_shell_buffer));
}

Shell *Board_Shell_Get(void)
{
    return &s_shell;
}

static int Shell_CmdSdInfo(int argc, char *argv[])
{
    Board_Sd_Info_t info;
    uint32_t free_mb = 0;
    uint32_t total_mb = 0;

    (void)argc;
    (void)argv;
    Board_Sd_GetInfo(&info);
    shellPrint(&s_shell, "SD CD=%s init=%s type=%s blocks=%lu size=%lu\r\n",
               info.present ? "yes" : "no",
               info.initialized ? "yes" : "no",
               info.card_type ? "SDHC/SDXC" : "SDSC",
               (unsigned long)info.block_count,
               (unsigned long)info.block_size);
    if (info.initialized)
    {
        uint32_t mb = (uint32_t)(((uint64_t)info.block_count * info.block_size) >> 20);
        shellPrint(&s_shell, "SD capacity ~%lu MB\r\n", (unsigned long)mb);
    }
    if (Board_Storage_IsMounted())
    {
        FRESULT res = Board_Storage_GetUsage(&free_mb, &total_mb);
        shellPrint(&s_shell, "FAT mount=yes usage res=%d free=%lu total=%lu MB\r\n",
                   (int)res, (unsigned long)free_mb, (unsigned long)total_mb);
    }
    else
    {
        shellPrint(&s_shell, "FAT mount=no\r\n");
    }
    return 0;
}

static int Shell_CmdSdMount(int argc, char *argv[])
{
    FRESULT res;

    (void)argc;
    (void)argv;
    Board_Storage_Unmount();
    res = Board_Storage_Mount();
    shellPrint(&s_shell, "f_mount(0:) = %d (%s)\r\n", (int)res,
               (res == FR_OK) ? "OK" : "failed");
    return 0;
}

static int Shell_CmdSdBlk(int argc, char *argv[])
{
    static uint8_t buf[512] __attribute__((aligned(4)));
    HAL_StatusTypeDef st;
    uint32_t t0;
    uint32_t i;
    uint32_t sector;

    (void)argc;
    (void)argv;
    (void)Board_Sd_TryInit();
    for (sector = 0U; sector < 2U; sector++)
    {
        t0 = HAL_GetTick();
        st = HAL_SD_ReadBlocks(&hsd, buf, sector, 1U, 2000U);
        shellPrint(&s_shell, "sdblk sec=%lu st=%d state=%u err=0x%lx t=%lums bytes=",
                   (unsigned long)sector, (int)st, (unsigned)hsd.State,
                   (unsigned long)hsd.ErrorCode,
                   (unsigned long)(HAL_GetTick() - t0));
        if (st == HAL_OK)
        {
            for (i = 0U; i < 8U; i++)
            {
                shellPrint(&s_shell, "%02X", (unsigned)buf[i]);
            }
            shellPrint(&s_shell, " ..510=%02X%02X", (unsigned)buf[510], (unsigned)buf[511]);
        }
        shellPrint(&s_shell, "\r\n");
    }
    return 0;
}

static int Shell_CmdSdTest(int argc, char *argv[])
{
    static const char payload[] = "Mangguo SDIO DMA PFCTRL + FatFs test\r\n";
    char readback[sizeof(payload)] = {0};
    FIL file;
    UINT written = 0;
    UINT read = 0;
    FRESULT res;
    uint8_t ok = 0;

    (void)argc;
    (void)argv;
    res = f_open(&file, "0:/sdtest.txt", FA_CREATE_ALWAYS | FA_WRITE);
    if (res == FR_OK)
    {
        res = f_write(&file, payload, (UINT)(sizeof(payload) - 1U), &written);
        f_close(&file);
    }
    if ((res == FR_OK) && (written == (UINT)(sizeof(payload) - 1U)))
    {
        res = f_open(&file, "0:/sdtest.txt", FA_READ);
        if (res == FR_OK)
        {
            res = f_read(&file, readback, (UINT)sizeof(readback), &read);
            f_close(&file);
            ok = ((res == FR_OK) && (read == (UINT)(sizeof(payload) - 1U)) &&
                  (memcmp(readback, payload, sizeof(payload) - 1U) == 0)) ? 1U : 0U;
        }
    }
    shellPrint(&s_shell, "sdtest %s (res=%d written=%u read=%u)\r\n",
               ok ? "PASS" : "FAIL", (int)res, (unsigned)written, (unsigned)read);
    return 0;
}

static int Shell_CmdLs(int argc, char *argv[])
{
    const char *path = (argc > 1) ? argv[1] : "0:/";
    DIR dir;
    FILINFO info;
    FRESULT res;

    res = f_opendir(&dir, path);
    if (res != FR_OK)
    {
        shellPrint(&s_shell, "ls: f_opendir('%s') = %d\r\n", path, (int)res);
        return -1;
    }
    for (;;)
    {
        res = f_readdir(&dir, &info);
        if ((res != FR_OK) || (info.fname[0] == '\0'))
        {
            break;
        }
        shellPrint(&s_shell, "%c %10lu %s\r\n",
                   (info.fattrib & AM_DIR) ? 'd' : '-',
                   (unsigned long)info.fsize,
                   info.fname);
    }
    f_closedir(&dir);
    return 0;
}

static int Shell_CmdCd(int argc, char *argv[])
{
    FRESULT res;

    if (argc < 2)
    {
        shellPrint(&s_shell, "usage: cd <path>\r\n");
        return -1;
    }
    res = f_chdir(argv[1]);
    shellPrint(&s_shell, "cd: %d\r\n", (int)res);
    return 0;
}

static int Shell_CmdHeap(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    shellPrint(&s_shell, "FreeRTOS heap free=%u bytes, tick=%lu\r\n",
               (unsigned)xPortGetFreeHeapSize(),
               (unsigned long)xTaskGetTickCount());
    return 0;
}

static int Shell_CmdConsole(int argc, char *argv[])
{
    Board_Console_Stats_t st;

    (void)argc;
    (void)argv;
    Board_Console_GetStats(&st);
    shellPrint(&s_shell, "console tx: bytes=%lu drop=%lu err=%lu\r\n",
               (unsigned long)st.tx_bytes, (unsigned long)st.tx_drop,
               (unsigned long)st.tx_err);
    shellPrint(&s_shell, "console rx: bytes=%lu drop=%lu ore=%lu err=%lu rearm_fail=%lu\r\n",
               (unsigned long)st.rx_bytes, (unsigned long)st.rx_drop,
               (unsigned long)st.rx_ore, (unsigned long)st.rx_err,
               (unsigned long)st.rx_rearm_fail);
    return 0;
}

SHELL_EXPORT_CMD(
    SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
    sdinfo, Shell_CmdSdInfo, show SD card and FatFs status);
SHELL_EXPORT_CMD(
    SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
    sdmount, Shell_CmdSdMount, mount FatFs volume 0:);
SHELL_EXPORT_CMD(
    SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
    sdtest, Shell_CmdSdTest, write and verify 0:/sdtest.txt);
SHELL_EXPORT_CMD(
    SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
    sdblk, Shell_CmdSdBlk, blocking read of SD sectors 0/1 (diagnostic));
SHELL_EXPORT_CMD(
    SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
    ls, Shell_CmdLs, list a FatFs directory);
SHELL_EXPORT_CMD(
    SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
    cd, Shell_CmdCd, change FatFs current directory);
SHELL_EXPORT_CMD(
    SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
    heap, Shell_CmdHeap, show FreeRTOS heap status);
SHELL_EXPORT_CMD(
    SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
    console, Shell_CmdConsole, show console TX/RX counters);
