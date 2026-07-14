/**
 * @file frame_queue.c
 * @brief Implementacao da fila limitada de metadados de quadros (FreeRTOS).
 */
#include "frame_queue.h"

#include "app_config.h"
#include "freertos/queue.h"

static QueueHandle_t g_queue = NULL;
static volatile uint32_t g_dropped = 0;

bool FrameQueueInit(void) {
  g_queue = xQueueCreate(FRAME_QUEUE_LENGTH, sizeof(FrameRecord));
  g_dropped = 0;
  return g_queue != NULL;
}

bool FrameQueuePush(const FrameRecord *record) {
  if (g_queue == NULL) {
    return false;
  }
  if (xQueueSend(g_queue, record, 0) != pdPASS) {
    g_dropped++;  // Overload: drop and account for it instead of blocking.
    return false;
  }
  return true;
}

bool FrameQueuePop(FrameRecord *out) {
  if (g_queue == NULL) {
    return false;
  }
  return xQueueReceive(g_queue, out, 0) == pdTRUE;
}

uint32_t FrameQueueDroppedCount(void) { return g_dropped; }
