// USART1 console transport. Kept ISR-minimal: the RX ISR only pushes one byte
// into a stream buffer; TX waits on a semaphore while DMA moves the data.
#include "Board_Console.h"
#include "main.h"
#include "usart.h"
#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"
#include "stream_buffer.h"
#include <string.h>

static StreamBufferHandle_t s_rx_stream = NULL;
static SemaphoreHandle_t s_tx_mutex = NULL;
static SemaphoreHandle_t s_tx_done = NULL;
static uint8_t s_rx_byte = 0;

// Task stacks live in CCMRAM (FreeRTOS heap), and DMA2 cannot read CCMRAM.
// All UART TX data is therefore copied through this SRAM bounce buffer.
#define BOARD_CONSOLE_TX_CHUNK 256U
static uint8_t s_tx_buf[BOARD_CONSOLE_TX_CHUNK] __attribute__((aligned(4)));

void Board_Console_Init(void)
{
    if (s_rx_stream == NULL)
    {
        s_rx_stream = xStreamBufferCreate(256U, 1U);
    }
    if (s_tx_mutex == NULL)
    {
        s_tx_mutex = xSemaphoreCreateMutex();
    }
    if (s_tx_done == NULL)
    {
        s_tx_done = xSemaphoreCreateBinary();
    }
    configASSERT((s_rx_stream != NULL) && (s_tx_mutex != NULL) && (s_tx_done != NULL));

    (void)HAL_UART_Receive_IT(&huart1, &s_rx_byte, 1U);
}

short Board_Console_Write(char *data, unsigned short len)
{
    const uint8_t *src = (const uint8_t *)data;
    uint32_t remaining = len;

    if ((data == NULL) || (len == 0U) || (s_tx_mutex == NULL) || (s_tx_done == NULL))
    {
        return 0;
    }

    if (xSemaphoreTake(s_tx_mutex, pdMS_TO_TICKS(1000U)) != pdTRUE)
    {
        return 0;
    }

    while (remaining > 0U)
    {
        uint32_t chunk = (remaining > BOARD_CONSOLE_TX_CHUNK) ? BOARD_CONSOLE_TX_CHUNK : remaining;

        memcpy(s_tx_buf, src, chunk);
        while (xSemaphoreTake(s_tx_done, 0U) == pdTRUE)
        {
        }
        if (HAL_UART_Transmit_DMA(&huart1, s_tx_buf, (uint16_t)chunk) != HAL_OK)
        {
            (void)xSemaphoreGive(s_tx_mutex);
            return 0;
        }
        if (xSemaphoreTake(s_tx_done, pdMS_TO_TICKS(2000U)) != pdTRUE)
        {
            (void)HAL_UART_AbortTransmit(&huart1);
            (void)xSemaphoreTake(s_tx_done, 0U);
            (void)xSemaphoreGive(s_tx_mutex);
            return 0;
        }
        src += chunk;
        remaining -= chunk;
    }

    (void)xSemaphoreGive(s_tx_mutex);
    return (short)len;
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

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart == &huart1)
    {
        BaseType_t woken = pdFALSE;
        if (s_rx_stream != NULL)
        {
            (void)xStreamBufferSendFromISR(s_rx_stream, &s_rx_byte, 1U, &woken);
        }
        (void)HAL_UART_Receive_IT(&huart1, &s_rx_byte, 1U);
        portYIELD_FROM_ISR(woken);
    }
}

void HAL_UART_TxCpltCallback(UART_HandleTypeDef *huart)
{
    if ((huart == &huart1) && (s_tx_done != NULL))
    {
        BaseType_t woken = pdFALSE;
        (void)xSemaphoreGiveFromISR(s_tx_done, &woken);
        portYIELD_FROM_ISR(woken);
    }
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    if (huart == &huart1)
    {
        // ORE ends the IT transfer and leaves RxState READY. PE/FE/NE keep
        // the receiver running, so only re-arm when HAL has stopped it.
        if (huart->RxState == HAL_UART_STATE_READY)
        {
            (void)HAL_UART_Receive_IT(&huart1, &s_rx_byte, 1U);
        }
    }
}
