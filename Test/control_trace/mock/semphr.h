#pragma once
typedef void *SemaphoreHandle_t;
#define xSemaphoreCreateMutex() ((void *)1)
#define xSemaphoreTake(lock, wait) (pdTRUE)
#define xSemaphoreGive(lock) ((void)0)
