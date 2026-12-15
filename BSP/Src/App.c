#include "App.h"
#include "Board_Lvgl.h"
#include "Board_Console.h"
#include "Board_Can.h"
#include "Board_Shell.h"
#include "Board_Storage.h"
#include "FreeRTOS.h"
#include "task.h"
#include "shell.h"
#include "emm42_motor.h"

#define APP_LVGL_TASK_STACK    3072U
#define APP_SHELL_TASK_STACK   2048U
#define APP_CANRX_TASK_STACK   512U
#define APP_LVGL_TASK_PRIO     2U
#define APP_SHELL_TASK_PRIO    3U
#define APP_CANRX_TASK_PRIO    2U

static void App_LvglTask(void *arg);
static void App_ShellTask(void *arg);
static void App_CanRxTask(void *arg);
static void App_CanRxNotify(void *context);

static TaskHandle_t s_can_rx_task;
static volatile uint8_t s_can_rx_ready;

void App_Init(void)
{
    BaseType_t result;

    result = xTaskCreate(App_CanRxTask, "canrx", APP_CANRX_TASK_STACK, NULL,
                         APP_CANRX_TASK_PRIO, &s_can_rx_task);
    configASSERT(result == pdPASS);

    // CAN1 1Mbps，Emm42 总线；任务启动前收到的帧留在库的 RX 队列，
    // 由 App_CanRxTask 启动时排空。
    emm42_motor_set_rx_notify(App_CanRxNotify, NULL);
    (void)Board_Can1_Start();

    result = xTaskCreate(App_LvglTask, "lvgl", APP_LVGL_TASK_STACK, NULL,
                         APP_LVGL_TASK_PRIO, NULL);
    configASSERT(result == pdPASS);

    result = xTaskCreate(App_ShellTask, "shell", APP_SHELL_TASK_STACK, NULL,
                         APP_SHELL_TASK_PRIO, NULL);
    configASSERT(result == pdPASS);
}

static void App_CanRxNotify(void *context)
{
    BaseType_t woken = pdFALSE;

    (void)context;
    if ((s_can_rx_task != NULL) && (s_can_rx_ready != 0U))
    {
        vTaskNotifyGiveFromISR(s_can_rx_task, &woken);
        portYIELD_FROM_ISR(woken);
    }
}

static void App_CanRxTask(void *arg)
{
    (void)arg;

    s_can_rx_ready = 1U;
    emm42_motor_process_rx();

    for (;;)
    {
        (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        emm42_motor_process_rx();
    }
}

static void App_LvglTask(void *arg)
{
    (void)arg;
    Board_Lvgl_Init();

    for (;;)
    {
        uint32_t delay = Board_Lvgl_Process();
        if (delay < 1U)
        {
            delay = 1U;
        }
        if (delay > 10U)
        {
            delay = 10U;
        }
        vTaskDelay(pdMS_TO_TICKS(delay));
    }
}

static void App_ShellTask(void *arg)
{
    Shell *shell;
    FRESULT res;

    (void)arg;
    Board_Console_Init();
    Board_Shell_Init();
    shell = Board_Shell_Get();
    shellPrint(shell, "\r\nMangguo: CAN1 start %s\r\n",
               Board_Can1_IsStarted() ? "OK" : "FAIL");

    // Mount at startup; sdmount can retry after a hot insertion.
    res = Board_Storage_Mount();
    shellPrint(shell, "Mangguo: FatFs mount %s (res=%d)\r\n",
               (res == FR_OK) ? "OK" : "FAIL", (int)res);

    shellTask(shell);
    for (;;)
    {
        vTaskDelay(pdMS_TO_TICKS(1000U));
    }
}
