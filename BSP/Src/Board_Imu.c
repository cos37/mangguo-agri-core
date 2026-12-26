// HWT101 陀螺仪 UART 绑定 + 后台任务。
// 模块接 USART2（PA2 TX / PA3 RX，核心板 U14），115200 8N1；协议解析在 Drivers/HWT101。
#include "Board_Imu.h"
#include "hwt101.h"
#include "main.h"
#include "usart.h"
#include "FreeRTOS.h"
#include "task.h"
#include "stream_buffer.h"
#include "semphr.h"
#include <string.h>

#define IMU_RX_BUF_SIZE        256U
#define IMU_NO_DATA_MS         3000U
#define IMU_TASK_STACK_WORDS   512U
#define IMU_TASK_PRIO          2U

static hwt101_t s_imu;
static StreamBufferHandle_t s_rx;
static SemaphoreHandle_t s_lock;
static Board_Imu_Snapshot_t s_snapshot;
static volatile uint8_t s_reinit_request;
static uint8_t s_ready;
static uint8_t s_uart_ready;
static uint32_t s_last_frame_ms;

static void Imu_Publish(void)
{
    if (s_lock == NULL)
    {
        return;
    }
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(10U)) != pdTRUE)
    {
        return;
    }
    s_snapshot.yaw_deg = hwt101_get_yaw_deg(&s_imu);
    s_snapshot.omega_dps = hwt101_get_omega_dps(&s_imu);
    s_snapshot.omega_rad_s = hwt101_get_omega_rad_s(&s_imu);
    s_snapshot.frames = s_imu.frame_count;
    s_snapshot.yaw_frames = s_imu.yaw_count;
    s_snapshot.omega_frames = s_imu.omega_count;
    s_snapshot.checksum_errors = s_imu.checksum_error_count;
    s_snapshot.last_frame_ms = s_last_frame_ms;
    s_snapshot.ready = s_ready;
    xSemaphoreGive(s_lock);
}

static void Imu_ClearRx(void)
{
    if (s_rx != NULL)
    {
        // ISR 可能正在写 StreamBuffer；短临界区内 reset。
        taskENTER_CRITICAL();
        (void)xStreamBufferReset(s_rx);
        taskEXIT_CRITICAL();
    }
}

// 取出串口字节解析；返回本轮完成的 yaw/omega 帧数。
static uint32_t Imu_Drain(void)
{
    uint8_t byte;
    uint32_t parsed = 0U;

    while ((s_rx != NULL) &&
           (xStreamBufferReceive(s_rx, &byte, 1U, 0U) == 1U))
    {
        if (hwt101_parse_byte(&s_imu, byte))
        {
            parsed++;
        }
    }
    if (parsed > 0U)
    {
        s_last_frame_ms = HAL_GetTick();
        s_ready = 1U;
    }
    Imu_Publish();
    return parsed;
}

// 初始化 USART2 为 115200 并打开 RXNE/错误中断；HWT101 无需配置命令。
static uint8_t Imu_Setup(void)
{
    s_ready = 0U;
    s_last_frame_ms = 0U;
    Imu_Publish();

    huart2.Init.BaudRate = 115200U;
    if (HAL_UART_Init(&huart2) != HAL_OK)
    {
        return 0U;
    }
    (void)USART2->SR;
    (void)USART2->DR;
    Imu_ClearRx();
    hwt101_init(&s_imu);
    HAL_NVIC_SetPriority(USART2_IRQn, 6U, 0U);
    HAL_NVIC_ClearPendingIRQ(USART2_IRQn);
    HAL_NVIC_EnableIRQ(USART2_IRQn);
    __HAL_UART_ENABLE_IT(&huart2, UART_IT_RXNE);
    USART2->CR3 |= USART_CR3_EIE;
    return 1U;
}

static void Board_Imu_Task(void *arg)
{
    (void)arg;

    for (;;)
    {
        if (s_reinit_request != 0U)
        {
            s_reinit_request = 0U;
            s_uart_ready = 0U;
            s_ready = 0U;
            Imu_Publish();
        }
        if (s_uart_ready == 0U)
        {
            if (!Imu_Setup())
            {
                vTaskDelay(pdMS_TO_TICKS(1000U));
                continue;
            }
            s_uart_ready = 1U;
        }

        (void)Imu_Drain();
        if ((s_ready != 0U) && (s_last_frame_ms != 0U) &&
            ((HAL_GetTick() - s_last_frame_ms) > IMU_NO_DATA_MS))
        {
            s_ready = 0U;
            Imu_Publish();
        }
        vTaskDelay(pdMS_TO_TICKS(10U));
    }
}

// USART2 接收中断：只把字节送入 StreamBuffer，解析在 Board_Imu_Task。
void USART2_IRQHandler(void)
{
    BaseType_t woken = pdFALSE;
    uint32_t sr = USART2->SR;

    if ((sr & (USART_SR_RXNE | USART_SR_ORE | USART_SR_NE |
               USART_SR_FE | USART_SR_PE)) != 0U)
    {
        uint8_t byte = (uint8_t)USART2->DR;
        if (((sr & USART_SR_RXNE) != 0U) && (s_rx != NULL))
        {
            (void)xStreamBufferSendFromISR(s_rx, &byte, 1U, &woken);
        }
    }
    portYIELD_FROM_ISR(woken);
}

void Board_Imu_Init(void)
{
    memset(&s_snapshot, 0, sizeof(s_snapshot));
    s_rx = xStreamBufferCreate(IMU_RX_BUF_SIZE, 1U);
    s_lock = xSemaphoreCreateMutex();
    configASSERT(s_rx != NULL);
    configASSERT(s_lock != NULL);
    if ((s_rx == NULL) || (s_lock == NULL))
    {
        return;
    }
    {
        BaseType_t result = xTaskCreate(Board_Imu_Task, "imu",
                                        IMU_TASK_STACK_WORDS, NULL,
                                        IMU_TASK_PRIO, NULL);
        configASSERT(result == pdPASS);
    }
}

void Board_Imu_RequestInit(void)
{
    s_reinit_request = 1U;
}

uint8_t Board_Imu_GetSnapshot(Board_Imu_Snapshot_t *out)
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
