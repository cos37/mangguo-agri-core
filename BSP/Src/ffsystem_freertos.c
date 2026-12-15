// FatFs R0.16 OS glue: FreeRTOS mutexes for FF_FS_REENTRANT.
#include "ff.h"
#include "FreeRTOS.h"
#include "semphr.h"

#if FF_FS_REENTRANT
static SemaphoreHandle_t s_fs_mutex[FF_VOLUMES + 1] = {0};

static int Board_Fs_CheckVolume(int vol)
{
    return (vol >= 0) && (vol <= FF_VOLUMES);
}

int ff_mutex_create(int vol)
{
    if (!Board_Fs_CheckVolume(vol))
    {
        return 0;
    }
    if (s_fs_mutex[vol] == NULL)
    {
        s_fs_mutex[vol] = xSemaphoreCreateMutex();
    }
    return (s_fs_mutex[vol] != NULL) ? 1 : 0;
}

void ff_mutex_delete(int vol)
{
    if (!Board_Fs_CheckVolume(vol))
    {
        return;
    }
    if (s_fs_mutex[vol] != NULL)
    {
        vSemaphoreDelete(s_fs_mutex[vol]);
        s_fs_mutex[vol] = NULL;
    }
}

int ff_mutex_take(int vol)
{
    if (!Board_Fs_CheckVolume(vol))
    {
        return 0;
    }
    if ((s_fs_mutex[vol] == NULL) && (ff_mutex_create(vol) == 0))
    {
        return 0;
    }
    return (xSemaphoreTake(s_fs_mutex[vol], pdMS_TO_TICKS(FF_FS_TIMEOUT)) == pdTRUE) ? 1 : 0;
}

void ff_mutex_give(int vol)
{
    if (!Board_Fs_CheckVolume(vol))
    {
        return;
    }
    if (s_fs_mutex[vol] != NULL)
    {
        (void)xSemaphoreGive(s_fs_mutex[vol]);
    }
}
#endif /* FF_FS_REENTRANT */
