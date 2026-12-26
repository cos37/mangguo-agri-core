#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

#include "stm32f4xx_hal.h"

// ---------------------------------------------------------------------------
// FreeRTOS Kernel V11.1.0 configuration
// - HAL time base is TIM6 (FreeRTOS owns SysTick/PendSV/SVC).
// - FreeRTOS heap is heap_4 placed in CCMRAM (64KB) to keep SRAM free for DMA.
// - Drivers using FreeRTOS ISR APIs must use NVIC priority >= 5 (numerically).
// ---------------------------------------------------------------------------

#define configUSE_PREEMPTION                         1
#define configUSE_TICKLESS_IDLE                      0
#define configUSE_IDLE_HOOK                          0
#define configUSE_TICK_HOOK                          0
#define configCPU_CLOCK_HZ                           (168000000UL)
#define configTICK_RATE_HZ                           (1000U)
#define configMAX_PRIORITIES                         (32)
#define configMINIMAL_STACK_SIZE                     (128)
#define configMAX_TASK_NAME_LEN                      (16)
#define configTICK_TYPE_WIDTH_IN_BITS                TICK_TYPE_WIDTH_32_BITS
#define configIDLE_SHOULD_YIELD                      1
#define configUSE_TASK_NOTIFICATIONS                 1
#define configTASK_NOTIFICATION_ARRAY_ENTRIES        1
#define configUSE_MUTEXES                            1
#define configUSE_RECURSIVE_MUTEXES                  1
#define configUSE_COUNTING_SEMAPHORES                1
#define configQUEUE_REGISTRY_SIZE                    8
#define configUSE_TRACE_FACILITY                     1
#define configUSE_STATS_FORMATTING_FUNCTIONS         0
#define configGENERATE_RUN_TIME_STATS                1
#define configRUN_TIME_COUNTER_TYPE                  uint32_t
// Run-time stats use DWT CYCCNT (168 MHz), see BSP/Src/Board_Perf.c.
extern void Board_Perf_Init(void);
extern uint32_t Board_Perf_GetCycles(void);
#define portCONFIGURE_TIMER_FOR_RUN_TIME_STATS()     Board_Perf_Init()
#define portGET_RUN_TIME_COUNTER_VALUE()             Board_Perf_GetCycles()
#define configCHECK_FOR_STACK_OVERFLOW               2
#define configUSE_MALLOC_FAILED_HOOK                 1
#define configUSE_APPLICATION_TASK_TAG               0
#define configSUPPORT_DYNAMIC_ALLOCATION             1
#define configSUPPORT_STATIC_ALLOCATION              0
#define configUSE_PORT_OPTIMISED_TASK_SELECTION      0
#define configTOTAL_HEAP_SIZE                        (40U * 1024U)
// The heap array is defined in BSP/Src/FreeRTOS_Heap.c so the project (not the
// vendored kernel) owns the CCMRAM placement.
#define configAPPLICATION_ALLOCATED_HEAP             1

// Software timers
#define configUSE_TIMERS                             1
#define configTIMER_TASK_PRIORITY                    2
#define configTIMER_QUEUE_LENGTH                     10
#define configTIMER_TASK_STACK_DEPTH                 256

// NVIC priority configuration (4 bits of preemption priority on STM32F4)
#define configLIBRARY_LOWEST_INTERRUPT_PRIORITY       15
#define configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY  5
#define configKERNEL_INTERRUPT_PRIORITY              (configLIBRARY_LOWEST_INTERRUPT_PRIORITY << 4)
#define configMAX_SYSCALL_INTERRUPT_PRIORITY         (configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY << 4)

// FreeRTOS owns these exception vectors; remove the CubeMX stubs in stm32f4xx_it.c.
#define vPortSVCHandler     SVC_Handler
#define xPortPendSVHandler  PendSV_Handler
#define xPortSysTickHandler SysTick_Handler

#define INCLUDE_vTaskPrioritySet             1
#define INCLUDE_uxTaskPriorityGet            1
#define INCLUDE_vTaskDelete                  1
#define INCLUDE_vTaskCleanUpResources        0
#define INCLUDE_vTaskSuspend                 1
#define INCLUDE_vTaskDelayUntil              1
#define INCLUDE_vTaskDelay                   1
#define INCLUDE_xTaskGetSchedulerState       1
#define INCLUDE_xTaskGetCurrentTaskHandle    1
#define INCLUDE_uxTaskGetStackHighWaterMark  1
#define INCLUDE_xTaskGetIdleTaskHandle       1
#define INCLUDE_xTimerPendFunctionCall       1

#define configASSERT(x)                       \
    if ((x) == 0)                             \
    {                                         \
        taskDISABLE_INTERRUPTS();             \
        for (;;)                              \
        {                                     \
        }                                     \
    }

#endif /* FREERTOS_CONFIG_H */
