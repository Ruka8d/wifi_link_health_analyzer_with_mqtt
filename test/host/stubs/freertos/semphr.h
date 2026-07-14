#ifndef HOSTTEST_FREERTOS_SEMPHR_H_
#define HOSTTEST_FREERTOS_SEMPHR_H_
#include "freertos/FreeRTOS.h"

// A mutex is a no-op on the host: the tests are single-threaded, so we only
// need the calls to compile and return success.
typedef void* SemaphoreHandle_t;

static inline SemaphoreHandle_t xSemaphoreCreateMutex(void) {
  return (SemaphoreHandle_t)1;  // any non-NULL handle
}
static inline BaseType_t xSemaphoreTake(SemaphoreHandle_t m, uint32_t ticks) {
  (void)m;
  (void)ticks;
  return pdTRUE;
}
static inline BaseType_t xSemaphoreGive(SemaphoreHandle_t m) {
  (void)m;
  return pdTRUE;
}

#endif  // HOSTTEST_FREERTOS_SEMPHR_H_
