#ifndef HOSTTEST_FREERTOS_H_
#define HOSTTEST_FREERTOS_H_
// Minimal FreeRTOS surface needed to host-compile the logic modules.
#include <stdint.h>

#define configMAX_PRIORITIES 25
#define tskIDLE_PRIORITY 0
#define portMAX_DELAY 0xFFFFFFFFu

typedef int BaseType_t;
#define pdTRUE 1
#define pdFALSE 0
#define pdPASS 1

#endif  // HOSTTEST_FREERTOS_H_
