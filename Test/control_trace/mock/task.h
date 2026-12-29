#pragma once
#include "FreeRTOS.h"
typedef void (*HostTask)(void *);
BaseType_t host_create(HostTask fn, const char *name, TaskHandle_t *handle);
#define xTaskCreate(fn, name, size, arg, prio, handle) host_create(fn, name, handle)
#define taskENTER_CRITICAL() ((void)0)
#define taskEXIT_CRITICAL() ((void)0)
#define xTaskGetTickCount() HAL_GetTick()
void vTaskDelay(uint32_t ms);
void vTaskDelayUntil(TickType_t *last, uint32_t ms);
void vTaskDelete(TaskHandle_t handle);
