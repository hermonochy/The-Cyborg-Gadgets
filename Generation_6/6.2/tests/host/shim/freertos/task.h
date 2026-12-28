#pragma once
#include "FreeRTOS.h"
inline BaseType_t xTaskCreatePinnedToCore(void (*entry)(void*), const char*, uint32_t, void* argument, UBaseType_t, TaskHandle_t*, BaseType_t) {
  std::thread(entry, argument).detach();
  return pdPASS;
}
inline void vTaskDelete(TaskHandle_t) {}
inline void vTaskDelay(TickType_t ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
