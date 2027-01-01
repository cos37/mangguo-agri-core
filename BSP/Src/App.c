#include "App.h"
#include "Board_Logo.h"
#include "Board_Led.h"
#include "Board_Console.h"
#include "Board_Log.h"
#include "Board_Flow.h"
#include "Board_Imu.h"
#include "Board_Can.h"
#include "Board_Control.h"
#include "Board_Motor.h"
#include "Board_Localization.h"
#include "Board_Shell.h"
#include "Board_Storage.h"
#include "FreeRTOS.h"
#include "task.h"
#include "shell.h"
#include "emm42_motor.h"

#define APP_LOGO_TASK_STACK    1024U
#define APP_SHELL_TASK_STACK   2048U
#define APP_CANRX_TASK_STACK   512U
#define APP_LOGO_TASK_PRIO     2U
#define APP_SHELL_TASK_PRIO    3U
// 100Hz + 四轮全开指令应答时，每 10ms 有 8+ 个回传帧；RX 解析必须高于 EKF/控制，
// 否则 CAN RX FIFO0 只有 3 帧，容易 overrun 导致 EKF 位置缺失/漏拍。
#define APP_CANRX_TASK_PRIO    6U

static void App_LogoTask(void *arg);
static void App_ShellTask(void *arg);
static void App_CanRxTask(void *arg);
static void App_CanRxNotify(void *context);

static TaskHandle_t s_can_rx_task;
static volatile uint8_t s_can_rx_ready;

void App_Init(void)
{
    BaseType_t result;

    // 上电默认点亮 LED2；KEY1~3 可在运行中切换/常亮/熄灭。
    Board_Led_Init();

    result = xTaskCreate(App_CanRxTask, "canrx", APP_CANRX_TASK_STACK, NULL,
                         APP_CANRX_TASK_PRIO, &s_can_rx_task);
    configASSERT(result == pdPASS);

    // 双 CAN 1Mbps，Emm42 总线；任务启动前收到的帧留在库的 RX 队列，
    // 由 App_CanRxTask 启动时排空。CAN2 必须在 CAN1 之后启动。
    emm42_motor_set_rx_notify(App_CanRxNotify, NULL);
    (void)Board_Can1_Start();
    (void)Board_Can2_Start();

    // 四轮 Emm42 共享实例：FL=1/RL=3 在 CAN1，FR=2/RR=4 在 CAN2（3/4 号电机对调后）；
    // EKF 和 Shell 台架共用。映射见 Board_Config.h。
    Board_Motor_Init();

    // The panel now shows only the static fat-fish logo on the healthy half;
    // LVGL/UI is intentionally not started. `logo` shell command can redraw it.
    result = xTaskCreate(App_LogoTask, "logo", APP_LOGO_TASK_STACK, NULL,
                         APP_LOGO_TASK_PRIO, NULL);
    configASSERT(result == pdPASS);

    result = xTaskCreate(App_ShellTask, "shell", APP_SHELL_TASK_STACK, NULL,
                         APP_SHELL_TASK_PRIO, NULL);
    configASSERT(result == pdPASS);

    // Low-priority FatFs logger task: drains the SRAM ring buffer in batches.
    Board_Log_Init();

    // LC307 optical flow on USART3 (PD8/PD9, CN10), 19200 8N1.
    Board_Flow_Init();

    // HWT101 gyro on USART2 (PA2/PA3, U14), 115200 8N1.
    Board_Imu_Init();

    // 100Hz 定位：四轮里程计 + HWT101 EKF（光流尚未接入）。
    Board_Localization_Init();

    // 100Hz LQR 控制任务（直行/横行 + yaw 保持）；默认 IDLE，需 `control` 命令启动。
    Board_Control_Init();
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

static void App_LogoTask(void *arg)
{
    (void)arg;

    Board_Logo_ShowDefault();
    vTaskDelete(NULL);
}

static void App_ShellTask(void *arg)
{
    Shell *shell;
    FRESULT res;

    (void)arg;
    Board_Console_Init();
    Board_Shell_Init();
    shell = Board_Shell_Get();
    shellPrint(shell, "\r\nMangguo: CAN1 start %s, CAN2 start %s\r\n",
               Board_Can1_IsStarted() ? "OK" : "FAIL",
               Board_Can2_IsStarted() ? "OK" : "FAIL");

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
