#pragma once
#include "FreeRTOS.h"
using TaskHandle_t = void*;
#define pdPASS 1
inline void vTaskDelay(TickType_t) {}
// Tasks do not run by themselves here: the simulator calls their work.
inline BaseType_t xTaskCreatePinnedToCore(void (*)(void*), const char*, uint32_t, void*, UBaseType_t, TaskHandle_t*, int) {
  return pdPASS;
}
inline void vTaskDelete(TaskHandle_t) {}
inline void xTaskNotifyGive(TaskHandle_t) {}
inline uint32_t ulTaskNotifyTake(BaseType_t, TickType_t) { return 0; }
