#pragma once
#include "FreeRTOS.h"
inline BaseType_t xTaskCreatePinnedToCore(void (*entry)(void*), const char*, uint32_t, void* argument, UBaseType_t, TaskHandle_t*, BaseType_t) {
  std::thread(entry, argument).detach();
  return pdPASS;
}
inline void vTaskDelete(TaskHandle_t) {}
inline void vTaskDelay(TickType_t ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

// Threads cannot be halted or ended from outside, so on a PC only a task that has ended can be taken down.
using StaticTask_t = int;
using StackType_t = uint8_t;
inline TaskHandle_t xTaskCreateStaticPinnedToCore(void (*entry)(void*), const char*, uint32_t, void* argument, UBaseType_t, StackType_t*, StaticTask_t* control, BaseType_t) {
  std::thread(entry, argument).detach();
  return reinterpret_cast<TaskHandle_t>(control);
}
inline void vTaskSuspend(TaskHandle_t task) {
  if (!task) pthread_exit(nullptr);
}
inline StackType_t* pxTaskGetStackStart(TaskHandle_t) { return nullptr; }  // Unknown.
inline void vTaskResume(TaskHandle_t) {}
enum eTaskState { eRunning, eReady, eBlocked, eSuspended, eDeleted };
inline eTaskState eTaskGetState(TaskHandle_t) { return eSuspended; }
inline TaskHandle_t xTaskGetCurrentTaskHandle() { return nullptr; }
