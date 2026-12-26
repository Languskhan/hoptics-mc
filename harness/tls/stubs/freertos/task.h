#pragma once
#include "FreeRTOS.h"
#include <pthread.h>
#include <unistd.h>
typedef pthread_t TaskHandle_t;
static inline BaseType_t xTaskCreatePinnedToCore(void (*f)(void *), const char *, uint32_t, void *a, UBaseType_t, TaskHandle_t *h, BaseType_t)
{
    pthread_t t;
    if (pthread_create(&t, 0, (void *(*)(void *))f, a))
        return 0;
    pthread_detach(t);
    if (h)
        *h = t;
    return pdPASS;
}
static inline void vTaskDelay(TickType_t ms) { usleep(ms * 1000); }
static inline TaskHandle_t xTaskGetCurrentTaskHandle(void) { return pthread_self(); }
static inline void vTaskDelete(TaskHandle_t) { pthread_exit(0); }
static inline UBaseType_t uxTaskGetStackHighWaterMark(void *) { return 2432; }
