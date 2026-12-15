// FatFs volume glue for the SDIO card (drive 0:).
#include "Board_Storage.h"
#include "Board_Sd.h"
#include "ff.h"
#include <stddef.h>

static FATFS s_fs;
static volatile uint8_t s_mounted = 0;

FRESULT Board_Storage_Mount(void)
{
    FRESULT res = f_mount(&s_fs, "0:", 1);
    s_mounted = (res == FR_OK) ? 1U : 0U;
    return res;
}

void Board_Storage_Unmount(void)
{
    (void)f_mount(NULL, "0:", 0);
    s_mounted = 0;
}

uint8_t Board_Storage_IsMounted(void)
{
    return s_mounted;
}

FRESULT Board_Storage_GetUsage(uint32_t *free_mb, uint32_t *total_mb)
{
    DWORD free_clusters = 0;
    FATFS *fs = NULL;
    FRESULT res;

    if ((free_mb == NULL) || (total_mb == NULL))
    {
        return FR_INVALID_PARAMETER;
    }

    res = f_getfree("0:", &free_clusters, &fs);
    if ((res == FR_OK) && (fs != NULL))
    {
        uint64_t cluster_bytes = (uint64_t)fs->csize * 512U;
        uint64_t total_clusters = (uint64_t)(fs->n_fatent - 2U);
        *total_mb = (uint32_t)((total_clusters * cluster_bytes) / (1024U * 1024U));
        *free_mb = (uint32_t)(((uint64_t)free_clusters * cluster_bytes) / (1024U * 1024U));
    }
    return res;
}
