// ---------------------------------------------------------------------------
// SDIO card driver + FatFs diskio backend.
//
// Transport: SDIO DMA (DMA2 Stream3/6 Channel4), 4-bit bus at 24MHz,
// 512-byte bounce buffers. Two buffers form a block-level ping-pong pipeline:
//   read : start the next sector while the CPU copies the completed sector.
//   write: stage the next sector while the current one is on the wire.
//
// SDIO DMA uses PFCTRL=1 (peripheral flow controller) + 4-beat peripheral/
// memory bursts (see RM0090 31.3.2 "SDIO/DMA interface"). With DMA as the
// flow controller (PFCTRL=0) SDIO's FIFO-half-full request stopped 4 words
// short: read left 4 words in the FIFO (NDTR=4), write failed with the card
// waiting for 16 bytes. With PFCTRL=1 both directions complete; see
// Core/Src/sdio.c and Docs/Logging.md.
// DMA requires 512-byte buffers aligned to 4 bytes (SDIO FIFO is 32-bit).
// ---------------------------------------------------------------------------
#include "Board_Sd.h"
#include "Board_Config.h"
#include "main.h"
#include "sdio.h"
#include "ff.h"
#include "diskio.h"
#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"
#include <string.h>

#define BOARD_SD_BLOCK_SIZE        512U
#define BOARD_SD_TRANSFER_TIMEOUT  pdMS_TO_TICKS(1000U)
#define BOARD_SD_READY_TIMEOUT     pdMS_TO_TICKS(1000U)

static uint8_t s_sd_buf[2][BOARD_SD_BLOCK_SIZE] __attribute__((aligned(32)));
static SemaphoreHandle_t s_sd_done = NULL;
static volatile uint8_t s_sd_ready = 0;
static volatile uint8_t s_card_removed = 0;

void Board_Sd_EarlyInit(void)
{
    GPIO_InitTypeDef init = {0};

    __HAL_RCC_GPIOA_CLK_ENABLE();
    init.Pin = SD_CD_Pin;
    init.Mode = GPIO_MODE_INPUT;
    init.Pull = GPIO_PULLUP;
    HAL_GPIO_Init(SD_CD_GPIO_Port, &init);
}

uint8_t Board_Sd_CdPresent(void)
{
    GPIO_PinState level = HAL_GPIO_ReadPin(SD_CD_GPIO_Port, SD_CD_Pin);
#if BOARD_SD_CD_ACTIVE_LOW
    return (level == GPIO_PIN_RESET) ? 1U : 0U;
#else
    return (level == GPIO_PIN_SET) ? 1U : 0U;
#endif
}

uint8_t Board_Sd_IsReady(void)
{
    return s_sd_ready;
}

static void Board_Sd_MarkError(void)
{
    s_sd_ready = 0;
    s_card_removed = 1;
}

uint8_t Board_Sd_TryInit(void)
{
    if (s_sd_done == NULL)
    {
        s_sd_done = xSemaphoreCreateBinary();
        if (s_sd_done == NULL)
        {
            return 0;
        }
    }

    if (!Board_Sd_CdPresent())
    {
        s_sd_ready = 0;
        s_card_removed = 1;
        return 0;
    }

    if (s_sd_ready && (hsd.State == HAL_SD_STATE_READY))
    {
        return 1;
    }

    // Re-init after a failed/removed card. The first init done in main() is
    // reused when the CD was never lost.
    if ((s_card_removed != 0U) || (hsd.State != HAL_SD_STATE_READY) ||
        (hsd.SdCard.LogBlockNbr == 0U))
    {
        if (hsd.State != HAL_SD_STATE_RESET)
        {
            (void)HAL_SD_DeInit(&hsd);
        }
        MX_SDIO_SD_Init();
    }

    s_sd_ready = ((hsd.State == HAL_SD_STATE_READY) &&
                  (hsd.SdCard.LogBlockNbr > 0U)) ? 1U : 0U;
    if (s_sd_ready)
    {
        s_card_removed = 0;
    }
    return s_sd_ready;
}

void Board_Sd_GetInfo(Board_Sd_Info_t *info)
{
    if (info == NULL)
    {
        return;
    }
    info->present = Board_Sd_CdPresent();
    info->initialized = s_sd_ready;
    info->card_type = (uint8_t)hsd.SdCard.CardType;
    info->block_count = hsd.SdCard.LogBlockNbr;
    info->block_size = hsd.SdCard.LogBlockSize;
}

static void Board_Sd_GiveDoneFromIsr(void)
{
    BaseType_t woken = pdFALSE;

    if (s_sd_done != NULL)
    {
        (void)xSemaphoreGiveFromISR(s_sd_done, &woken);
    }
    portYIELD_FROM_ISR(woken);
}

void HAL_SD_RxCpltCallback(SD_HandleTypeDef *sd)
{
    if (sd == &hsd)
    {
        Board_Sd_GiveDoneFromIsr();
    }
}

void HAL_SD_TxCpltCallback(SD_HandleTypeDef *sd)
{
    if (sd == &hsd)
    {
        Board_Sd_GiveDoneFromIsr();
    }
}

void HAL_SD_ErrorCallback(SD_HandleTypeDef *sd)
{
    if (sd == &hsd)
    {
        Board_Sd_GiveDoneFromIsr();
    }
}

void HAL_SD_AbortCallback(SD_HandleTypeDef *sd)
{
    if (sd == &hsd)
    {
        Board_Sd_GiveDoneFromIsr();
    }
}

static void Board_Sd_DrainDone(void)
{
    if (s_sd_done != NULL)
    {
        while (xSemaphoreTake(s_sd_done, 0U) == pdTRUE)
        {
        }
    }
}

static uint8_t Board_Sd_WaitDone(void)
{
    if (s_sd_done == NULL)
    {
        return 0;
    }
    if (xSemaphoreTake(s_sd_done, BOARD_SD_TRANSFER_TIMEOUT) != pdTRUE)
    {
        (void)HAL_SD_Abort(&hsd);
        HAL_NVIC_EnableIRQ(SDIO_IRQn);
        Board_Sd_MarkError();
        return 0;
    }
    HAL_NVIC_EnableIRQ(SDIO_IRQn);
    if (hsd.ErrorCode != HAL_SD_ERROR_NONE)
    {
        Board_Sd_MarkError();
        return 0;
    }
    return 1;
}

static uint8_t Board_Sd_WaitCardReady(void)
{
    TickType_t start = xTaskGetTickCount();

    while (HAL_SD_GetCardState(&hsd) != HAL_SD_CARD_TRANSFER)
    {
        if ((xTaskGetTickCount() - start) > BOARD_SD_READY_TIMEOUT)
        {
            Board_Sd_MarkError();
            return 0;
        }
        vTaskDelay(1U);
    }
    return 1;
}

static uint8_t Board_Sd_StartRead(uint32_t sector, uint8_t *buf)
{
    Board_Sd_DrainDone();
    hsd.ErrorCode = HAL_SD_ERROR_NONE;
    if (HAL_SD_ReadBlocks_DMA(&hsd, buf, sector, 1U) != HAL_OK)
    {
        Board_Sd_MarkError();
        return 0;
    }
    return 1;
}

static uint8_t Board_Sd_StartWrite(uint32_t sector, uint8_t *buf)
{
    Board_Sd_DrainDone();
    hsd.ErrorCode = HAL_SD_ERROR_NONE;
    if (HAL_SD_WriteBlocks_DMA(&hsd, buf, sector, 1U) != HAL_OK)
    {
        Board_Sd_MarkError();
        return 0;
    }
    return 1;
}

DSTATUS disk_status(BYTE pdrv)
{
    if (pdrv != 0U)
    {
        return STA_NOINIT;
    }
    if (!Board_Sd_CdPresent())
    {
        s_sd_ready = 0;
        s_card_removed = 1;
        return (DSTATUS)(STA_NOINIT | STA_NODISK);
    }
    return s_sd_ready ? 0U : (DSTATUS)STA_NOINIT;
}

DSTATUS disk_initialize(BYTE pdrv)
{
    if (pdrv != 0U)
    {
        return STA_NOINIT;
    }
    if (Board_Sd_TryInit())
    {
        return 0U;
    }
    return (DSTATUS)(STA_NOINIT | ((Board_Sd_CdPresent() == 0U) ? STA_NODISK : 0U));
}

DRESULT disk_read(BYTE pdrv, BYTE *buff, LBA_t sector, UINT count)
{
    uint32_t lba = (uint32_t)sector;

    if ((pdrv != 0U) || (buff == NULL) || (count == 0U))
    {
        return RES_PARERR;
    }
    if (!s_sd_ready)
    {
        return RES_NOTRDY;
    }
    if (!Board_Sd_StartRead(lba, s_sd_buf[0]))
    {
        return RES_ERROR;
    }

    for (UINT i = 0U; i < count; i++)
    {
        if (!Board_Sd_WaitDone())
        {
            return RES_ERROR;
        }
        // Keep the SDIO data path busy while the CPU copies the last sector.
        if ((i + 1U) < count)
        {
            if (!Board_Sd_StartRead(lba + i + 1U, s_sd_buf[(i + 1U) & 1U]))
            {
                return RES_ERROR;
            }
        }
        memcpy(buff + (i * BOARD_SD_BLOCK_SIZE), s_sd_buf[i & 1U], BOARD_SD_BLOCK_SIZE);
    }
    return RES_OK;
}

DRESULT disk_write(BYTE pdrv, const BYTE *buff, LBA_t sector, UINT count)
{
    uint32_t lba = (uint32_t)sector;

    if ((pdrv != 0U) || (buff == NULL) || (count == 0U))
    {
        return RES_PARERR;
    }
    if (!s_sd_ready)
    {
        return RES_NOTRDY;
    }

    memcpy(s_sd_buf[0], buff, BOARD_SD_BLOCK_SIZE);
    if (!Board_Sd_StartWrite(lba, s_sd_buf[0]))
    {
        return RES_ERROR;
    }

    for (UINT i = 0U; i < count; i++)
    {
        // While the current sector is on the wire, stage the next one.
        if ((i + 1U) < count)
        {
            memcpy(s_sd_buf[(i + 1U) & 1U],
                   buff + ((i + 1U) * BOARD_SD_BLOCK_SIZE),
                   BOARD_SD_BLOCK_SIZE);
        }
        if (!Board_Sd_WaitDone())
        {
            return RES_ERROR;
        }
        if (!Board_Sd_WaitCardReady())
        {
            return RES_ERROR;
        }
        if ((i + 1U) < count)
        {
            if (!Board_Sd_StartWrite(lba + i + 1U, s_sd_buf[(i + 1U) & 1U]))
            {
                return RES_ERROR;
            }
        }
    }
    return RES_OK;
}

DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void *buff)
{
    if (pdrv != 0U)
    {
        return RES_PARERR;
    }
    if (!s_sd_ready)
    {
        return RES_NOTRDY;
    }

    switch (cmd)
    {
        case CTRL_SYNC:
            return RES_OK;

        case GET_SECTOR_COUNT:
            if (buff == NULL)
            {
                return RES_PARERR;
            }
            *(LBA_t *)buff = hsd.SdCard.LogBlockNbr;
            return RES_OK;

        case GET_SECTOR_SIZE:
            if (buff == NULL)
            {
                return RES_PARERR;
            }
            *(WORD *)buff = (WORD)hsd.SdCard.LogBlockSize;
            return RES_OK;

        case GET_BLOCK_SIZE:
            if (buff == NULL)
            {
                return RES_PARERR;
            }
            *(DWORD *)buff = 1U;
            return RES_OK;

        default:
            return RES_PARERR;
    }
}
