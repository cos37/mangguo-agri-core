// LC307 光流模块 UART 绑定 + 后台任务。
// 模块接 USART6（PC6 TX / PC7 RX，底板 CN9），19200 8N1；协议/配置命令在 Drivers/LC307。
#include "Board_Flow.h"
#include "main.h"
#include "usart.h"
#include "FreeRTOS.h"
#include "task.h"
#include "stream_buffer.h"
#include "semphr.h"
#include <string.h>

#define FLOW_RX_BUF_SIZE        256U
#define FLOW_RX_BYTE_TIMEOUT_MS 50U
#define FLOW_TX_TIMEOUT_MS      50U
#define FLOW_LISTEN_MS          1500U
#define FLOW_BOOT_FRAME_MS      3500U
#define FLOW_NO_DATA_MS         2000U
#define FLOW_TASK_STACK_WORDS   1024U
#define FLOW_TASK_PRIO          2U

static lc307_t s_flow;
static StreamBufferHandle_t s_rx;
static SemaphoreHandle_t s_lock;
static Board_Flow_Snapshot_t s_snapshot;
static volatile uint8_t s_reinit_request;
static volatile uint8_t s_reset_stats_request;
static uint8_t s_ready;
static uint32_t s_config_attempts;
static uint32_t s_last_frame_ms;
static uint32_t s_valid_frames;
static int32_t s_sum_x;
static int32_t s_sum_y;
static int32_t s_max_abs_x;
static int32_t s_max_abs_y;
static uint32_t s_sum_timespan_us;

static void Flow_Publish(void)
{
    if (s_lock == NULL)
    {
        return;
    }
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(10U)) != pdTRUE)
    {
        return;
    }
    s_snapshot.data = s_flow.data;
    s_snapshot.frames = s_flow.frame_count;
    s_snapshot.checksum_errors = s_flow.checksum_errors;
    s_snapshot.format_errors = s_flow.format_errors;
    s_snapshot.invalid_frames = s_flow.invalid_count;
    s_snapshot.config_attempts = s_config_attempts;
    s_snapshot.last_frame_ms = s_last_frame_ms;
    s_snapshot.ready = s_ready;
    s_snapshot.valid = (s_ready && (s_flow.data.valid != 0U)) ? 1U : 0U;
    s_snapshot.valid_frames = s_valid_frames;
    s_snapshot.sum_x = s_sum_x;
    s_snapshot.sum_y = s_sum_y;
    s_snapshot.max_abs_x = s_max_abs_x;
    s_snapshot.max_abs_y = s_max_abs_y;
    s_snapshot.sum_timespan_us = s_sum_timespan_us;
    xSemaphoreGive(s_lock);
}

static void Flow_ClearRx(void)
{
    if (s_rx != NULL)
    {
        // ISR 可能正在写 StreamBuffer；短临界区内 reset，避免与 ISR 并发。
        taskENTER_CRITICAL();
        (void)xStreamBufferReset(s_rx);
        taskEXIT_CRITICAL();
    }
}

// 取出当前串口字节交给解析器，并发布快照；返回本次完成的帧数。
static uint32_t Flow_Drain(void)
{
    uint8_t byte;
    uint32_t parsed = 0U;

    while ((s_rx != NULL) &&
           (xStreamBufferReceive(s_rx, &byte, 1U, 0U) == 1U))
    {
        if (lc307_parse_byte(&s_flow, byte))
        {
            parsed++;
            if (s_flow.data.valid != 0U)
            {
                int32_t fx = (int32_t)s_flow.data.flow_x;
                int32_t fy = (int32_t)s_flow.data.flow_y;
                int32_t ax = (fx < 0) ? -fx : fx;
                int32_t ay = (fy < 0) ? -fy : fy;

                s_valid_frames++;
                s_sum_x += fx;
                s_sum_y += fy;
                if (ax > s_max_abs_x)
                {
                    s_max_abs_x = ax;
                }
                if (ay > s_max_abs_y)
                {
                    s_max_abs_y = ay;
                }
                s_sum_timespan_us += (uint32_t)s_flow.data.timespan_us;
            }
        }
    }
    if (parsed > 0U)
    {
        s_last_frame_ms = HAL_GetTick();
    }
    Flow_Publish();
    return parsed;
}

static uint8_t Flow_ReadAck(uint8_t ack[3], uint32_t timeout_ms)
{
    uint32_t i;

    for (i = 0U; i < 3U; i++)
    {
        if ((s_rx == NULL) ||
            (xStreamBufferReceive(s_rx, &ack[i], 1U,
                                  pdMS_TO_TICKS(timeout_ms)) != 1U))
        {
            return 0U;
        }
    }
    return 1U;
}

// 发送一条命令并等待 3 字节应答；start 命令首字节 0xAA 应答首字节 0xAB。
static uint8_t Flow_SendAckCommand(const uint8_t *cmd, uint16_t length,
                                   uint8_t expected_ack)
{
    uint8_t ack[3];

    if (HAL_UART_Transmit(&huart6, (uint8_t *)cmd, length,
                          FLOW_TX_TIMEOUT_MS) != HAL_OK)
    {
        return 0U;
    }
    if (!Flow_ReadAck(ack, FLOW_RX_BYTE_TIMEOUT_MS))
    {
        return 0U;
    }
    // 应答：[0]=命令类型，[1]=0x00 成功，[2]=前两字节异或。
    return ((ack[0] == expected_ack) && (ack[1] == 0x00U) &&
            ((uint8_t)(ack[0] ^ ack[1]) == ack[2])) ? 1U : 0U;
}

// 上电配置：0xAA 进入配置，0xAB 内部参数，0xBB×162 写寄存器，0xDD 结束。
static uint8_t Flow_Configure(void)
{
    uint8_t cmd[LC307_START_CMD_LEN];
    size_t pairs = 0U;
    size_t i;
    const uint8_t *table;

    Flow_ClearRx();
    lc307_init(&s_flow);
    {
        uint16_t len = (uint16_t)lc307_build_start_command(cmd);
        if (!Flow_SendAckCommand(cmd, len, 0xABU))
        {
            return 0U;
        }
    }

    table = lc307_get_config_table(&pairs);
    for (i = 0U; i < pairs; i++)
    {
        uint8_t reg[LC307_REG_CMD_LEN];
        (void)lc307_build_register_command(table[i * 2U], table[i * 2U + 1U],
                                           reg);
        if (!Flow_SendAckCommand(reg, (uint16_t)LC307_REG_CMD_LEN, 0xBBU))
        {
            return 0U;
        }
    }

    {
        uint8_t end = LC307_CMD_END;
        if (HAL_UART_Transmit(&huart6, &end, 1U, FLOW_TX_TIMEOUT_MS) != HAL_OK)
        {
            return 0U;
        }
    }
    return 1U;
}

static uint8_t Flow_WaitFrames(uint32_t wait_ms)
{
    TickType_t start = xTaskGetTickCount();

    while ((xTaskGetTickCount() - start) < pdMS_TO_TICKS(wait_ms))
    {
        if (Flow_Drain() > 0U)
        {
            return 1U;
        }
        vTaskDelay(pdMS_TO_TICKS(5U));
    }
    return 0U;
}

// 初始化 USART6/模块。返回 0 表示本轮失败，调用方稍后重试。
static uint8_t Flow_Setup(void)
{
    s_ready = 0U;
    s_last_frame_ms = 0U;
    Flow_Publish();

    huart6.Init.BaudRate = 19200U;
    if (HAL_UART_Init(&huart6) != HAL_OK)
    {
        return 0U;
    }
    // 清掉重新初始化前的残留标志，再打开 RXNE/错误中断。
    (void)USART6->SR;
    (void)USART6->DR;
    Flow_ClearRx();
    lc307_init(&s_flow);
    HAL_NVIC_SetPriority(USART6_IRQn, 6U, 0U);
    HAL_NVIC_ClearPendingIRQ(USART6_IRQn);
    HAL_NVIC_EnableIRQ(USART6_IRQn);
    __HAL_UART_ENABLE_IT(&huart6, UART_IT_RXNE);
    USART6->CR3 |= USART_CR3_EIE;

    // 先监听 1.5s：若模块只复位了 MCU、没有断电，它应该已经在输出，直接跳过配置。
    if (Flow_WaitFrames(FLOW_LISTEN_MS))
    {
        s_ready = 1U;
        Flow_Publish();
        return 1U;
    }

    s_config_attempts++;
    Flow_Publish();
    if (!Flow_Configure())
    {
        Flow_Publish();
        return 0U;
    }

    // 配置后模块要再输出约 128 帧（约 2.6s）才开始给有效数据。
    Flow_ClearRx();
    lc307_init(&s_flow);
    s_last_frame_ms = 0U;
    if (Flow_WaitFrames(FLOW_BOOT_FRAME_MS))
    {
        s_ready = 1U;
        Flow_Publish();
        return 1U;
    }
    Flow_Publish();
    return 0U;
}

static void Board_Flow_Task(void *arg)
{
    (void)arg;

    for (;;)
    {
        if (s_reset_stats_request != 0U)
        {
            s_reset_stats_request = 0U;
            s_valid_frames = 0U;
            s_sum_x = 0;
            s_sum_y = 0;
            s_max_abs_x = 0;
            s_max_abs_y = 0;
            s_sum_timespan_us = 0U;
            Flow_Publish();
        }

        if (s_reinit_request != 0U)
        {
            s_reinit_request = 0U;
            s_ready = 0U;
            Flow_Publish();
        }

        if (s_ready != 0U)
        {
            (void)Flow_Drain();
            if ((s_last_frame_ms != 0U) &&
                ((HAL_GetTick() - s_last_frame_ms) > FLOW_NO_DATA_MS))
            {
                s_ready = 0U;
                Flow_Publish();
            }
            vTaskDelay(pdMS_TO_TICKS(10U));
        }
        else
        {
            if (!Flow_Setup())
            {
                vTaskDelay(pdMS_TO_TICKS(1000U));
            }
        }
    }
}

// USART6 接收中断：只把字节送入 StreamBuffer，解析在 Board_Flow_Task。
void USART6_IRQHandler(void)
{
    BaseType_t woken = pdFALSE;
    uint32_t sr = USART6->SR;

    if ((sr & (USART_SR_RXNE | USART_SR_ORE | USART_SR_NE |
               USART_SR_FE | USART_SR_PE)) != 0U)
    {
        uint8_t byte = (uint8_t)USART6->DR;
        if (((sr & USART_SR_RXNE) != 0U) && (s_rx != NULL))
        {
            (void)xStreamBufferSendFromISR(s_rx, &byte, 1U, &woken);
        }
    }
    portYIELD_FROM_ISR(woken);
}

void Board_Flow_Init(void)
{
    memset(&s_snapshot, 0, sizeof(s_snapshot));
    s_rx = xStreamBufferCreate(FLOW_RX_BUF_SIZE, 1U);
    s_lock = xSemaphoreCreateMutex();
    configASSERT(s_rx != NULL);
    configASSERT(s_lock != NULL);
    if ((s_rx == NULL) || (s_lock == NULL))
    {
        return;
    }
    {
        BaseType_t result = xTaskCreate(Board_Flow_Task, "flow",
                                        FLOW_TASK_STACK_WORDS, NULL,
                                        FLOW_TASK_PRIO, NULL);
        configASSERT(result == pdPASS);
    }
}

void Board_Flow_RequestInit(void)
{
    s_reinit_request = 1U;
}

void Board_Flow_ResetStats(void)
{
    s_reset_stats_request = 1U;
}

uint8_t Board_Flow_GetSnapshot(Board_Flow_Snapshot_t *out)
{
    if ((out == NULL) || (s_lock == NULL))
    {
        return 0U;
    }
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(10U)) != pdTRUE)
    {
        return 0U;
    }
    *out = s_snapshot;
    xSemaphoreGive(s_lock);
    return 1U;
}
