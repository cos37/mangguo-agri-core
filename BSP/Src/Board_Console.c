// USART1 console transport.
//
// RX: one-byte interrupt -> 1024B StreamBuffer. The shell read is a normal
//     blocking task wait; an ORE/error path clears the flags and re-arms the
//     receiver, otherwise the shell would wait forever with RxState=READY.
// TX: DMA2 Stream7 from a 4KB ring buffer. Board_Console_Write only enqueues
//     and kicks the DMA; the TxCplt ISR starts the next chunk. This replaces
//     the previous 256B synchronous DMA wait (up to 2s per chunk).
#include "Board_Console.h"
#include "main.h"
#include "usart.h"
#include "FreeRTOS.h"
#include "task.h"
#include "stream_buffer.h"
#include <string.h>

static StreamBufferHandle_t s_rx_stream = NULL;
static uint8_t s_rx_byte = 0;

#define BOARD_CONSOLE_RX_STREAM 256U
#define BOARD_CONSOLE_TX_RING   4096U
static uint8_t s_tx_ring[BOARD_CONSOLE_TX_RING] __attribute__((aligned(4)));
static volatile uint16_t s_tx_head = 0U;
static volatile uint16_t s_tx_tail = 0U;
static volatile uint16_t s_tx_count = 0U;
static volatile uint16_t s_tx_dma_len = 0U;
static volatile uint8_t s_tx_dma_busy = 0U;

static volatile Board_Console_Stats_t s_stats;

static void Console_TxStart(void)
{
    uint16_t chunk;

    if ((s_tx_dma_busy != 0U) || (s_tx_count == 0U))
    {
        return;
    }
    chunk = (uint16_t)(BOARD_CONSOLE_TX_RING - s_tx_tail);
    if (chunk > s_tx_count)
    {
        chunk = s_tx_count;
    }
    s_tx_dma_len = chunk;
    s_tx_dma_busy = 1U;
    if (HAL_UART_Transmit_DMA(&huart1, &s_tx_ring[s_tx_tail], chunk) != HAL_OK)
    {
        // Drop this chunk rather than leaving the ring permanently busy.
        s_stats.tx_err++;
        s_stats.tx_drop += chunk;
        s_tx_tail = (uint16_t)((s_tx_tail + chunk) % BOARD_CONSOLE_TX_RING);
        s_tx_count = (uint16_t)(s_tx_count - chunk);
        s_tx_dma_len = 0U;
        s_tx_dma_busy = 0U;
    }
}

void Board_Console_Init(void)
{
    if (s_rx_stream == NULL)
    {
        s_rx_stream = xStreamBufferCreate(BOARD_CONSOLE_RX_STREAM, 1U);
    }
    memset((void *)&s_stats, 0, sizeof(s_stats));
    s_tx_head = 0U;
    s_tx_tail = 0U;
    s_tx_count = 0U;
    s_tx_dma_len = 0U;
    s_tx_dma_busy = 0U;
    configASSERT(s_rx_stream != NULL);

    (void)HAL_UART_Receive_IT(&huart1, &s_rx_byte, 1U);
}

short Board_Console_Write(char *data, unsigned short len)
{
    uint32_t accepted = 0U;

    if ((data == NULL) || (len == 0U) || (s_rx_stream == NULL))
    {
        return 0;
    }

    // The ring has one producer (task critical section) and one consumer
    // (TxCplt ISR). Copy only into free space; never touch the DMA region.
    taskENTER_CRITICAL();
    {
        uint16_t space = (uint16_t)(BOARD_CONSOLE_TX_RING - s_tx_count);

        if (space > len)
        {
            space = len;
        }
        accepted = space;
        while (space > 0U)
        {
            s_tx_ring[s_tx_head] = (uint8_t)data[accepted - space];
            s_tx_head = (uint16_t)((s_tx_head + 1U) % BOARD_CONSOLE_TX_RING);
            space--;
        }
        s_tx_count = (uint16_t)(s_tx_count + accepted);
        if ((accepted > 0U) && (s_tx_dma_busy == 0U))
        {
            Console_TxStart();
        }
    }
    taskEXIT_CRITICAL();

    s_stats.tx_bytes += accepted;
    s_stats.tx_drop += (uint32_t)len - accepted;
    return (short)accepted;
}

short Board_Console_Read(char *data, unsigned short len)
{
    size_t received;

    if ((data == NULL) || (len == 0U) || (s_rx_stream == NULL))
    {
        return 0;
    }
    received = xStreamBufferReceive(s_rx_stream, data, len, portMAX_DELAY);
    return (short)received;
}

void Board_Console_GetStats(Board_Console_Stats_t *out)
{
    if (out == NULL)
    {
        return;
    }
    *out = s_stats;
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart == &huart1)
    {
        BaseType_t woken = pdFALSE;

        s_stats.rx_bytes++;
        if (s_rx_stream != NULL)
        {
            if (xStreamBufferSendFromISR(s_rx_stream, &s_rx_byte, 1U, &woken) == 0U)
            {
                s_stats.rx_drop++;
            }
        }
        if (HAL_UART_Receive_IT(&huart1, &s_rx_byte, 1U) != HAL_OK)
        {
            // Recover instead of silently leaving the receiver stopped.
            s_stats.rx_rearm_fail++;
            __HAL_UART_CLEAR_OREFLAG(huart);
            if (huart->RxState != HAL_UART_STATE_READY)
            {
                (void)HAL_UART_AbortReceive(huart);
            }
            if (HAL_UART_Receive_IT(&huart1, &s_rx_byte, 1U) != HAL_OK)
            {
                s_stats.rx_rearm_fail++;
            }
        }
        portYIELD_FROM_ISR(woken);
    }
}

void HAL_UART_TxCpltCallback(UART_HandleTypeDef *huart)
{
    uint16_t chunk;

    if ((huart != &huart1) || (s_tx_dma_busy == 0U))
    {
        return;
    }
    chunk = s_tx_dma_len;
    s_tx_tail = (uint16_t)((s_tx_tail + chunk) % BOARD_CONSOLE_TX_RING);
    s_tx_count = (uint16_t)(s_tx_count - chunk);
    s_tx_dma_len = 0U;
    s_tx_dma_busy = 0U;
    Console_TxStart();
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    uint32_t error;

    if (huart != &huart1)
    {
        return;
    }
    error = huart->ErrorCode;
    if ((error & (HAL_UART_ERROR_PE | HAL_UART_ERROR_FE |
                  HAL_UART_ERROR_NE | HAL_UART_ERROR_ORE)) != 0U)
    {
        s_stats.rx_err++;
    }
    if ((error & HAL_UART_ERROR_ORE) != 0U)
    {
        s_stats.rx_ore++;
    }

    // ORE is a blocking error in HAL: it leaves RxState=READY and disables
    // RXNEIE. Clear the flags BEFORE re-arming, otherwise the interrupt
    // re-enters immediately and the receiver can be left stopped.
    __HAL_UART_CLEAR_OREFLAG(huart);
    __HAL_UART_CLEAR_NEFLAG(huart);
    __HAL_UART_CLEAR_FEFLAG(huart);
    __HAL_UART_CLEAR_PEFLAG(huart);
    huart->ErrorCode = HAL_UART_ERROR_NONE;

    // A non-blocking PE/FE/NE error leaves the receiver running (BUSY_RX);
    // only re-arm when HAL actually stopped it.
    if (huart->RxState == HAL_UART_STATE_READY)
    {
        if (HAL_UART_Receive_IT(&huart1, &s_rx_byte, 1U) != HAL_OK)
        {
            s_stats.rx_rearm_fail++;
            (void)HAL_UART_AbortReceive(huart);
            if (HAL_UART_Receive_IT(&huart1, &s_rx_byte, 1U) != HAL_OK)
            {
                s_stats.rx_rearm_fail++;
            }
        }
    }

    // TX DMA error: HAL has already put gState back to READY. Drop the
    // failed chunk and let the next one go; never wait for a semaphore.
    if ((s_tx_dma_busy != 0U) && (huart->gState == HAL_UART_STATE_READY))
    {
        uint16_t chunk = s_tx_dma_len;
        s_stats.tx_err++;
        s_stats.tx_drop += chunk;
        s_tx_tail = (uint16_t)((s_tx_tail + chunk) % BOARD_CONSOLE_TX_RING);
        s_tx_count = (uint16_t)(s_tx_count - chunk);
        s_tx_dma_len = 0U;
        s_tx_dma_busy = 0U;
        Console_TxStart();
    }
}
