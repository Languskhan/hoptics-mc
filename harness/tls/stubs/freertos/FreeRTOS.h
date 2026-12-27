#pragma once
// FreeRTOS on threads, as far as the web server and hx_tls use it
#include <stdint.h>
typedef int BaseType_t;
typedef unsigned UBaseType_t;
typedef uint32_t TickType_t;
#define pdPASS 1
#define pdTRUE 1
#define portTICK_RATE_MS 1
#define portTICK_PERIOD_MS 1
#define tskNO_AFFINITY 0x7fffffff
#define tskIDLE_PRIORITY 0
#define portMAX_DELAY 0xffffffffu
#define pdMS_TO_TICKS(ms) ((TickType_t)(ms))
