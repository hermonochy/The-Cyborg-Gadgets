#pragma once
#include "FreeRTOS.h"
inline SemaphoreHandle_t xSemaphoreCreateRecursiveMutex() { return new hostrtos::Semaphore; }
inline SemaphoreHandle_t xSemaphoreCreateBinary() { return new hostrtos::Semaphore; }
inline void vSemaphoreDelete(SemaphoreHandle_t s) { delete s; }
inline void xSemaphoreTakeRecursive(SemaphoreHandle_t s, uint32_t) { s->recursive.lock(); }
inline void xSemaphoreGiveRecursive(SemaphoreHandle_t s) { s->recursive.unlock(); }
inline void xSemaphoreGive(SemaphoreHandle_t s) {
  std::lock_guard<std::mutex> lock(s->mutex);
  s->available = true;
  s->changed.notify_one();
}
inline void xSemaphoreGiveFromISR(SemaphoreHandle_t s, BaseType_t*) { xSemaphoreGive(s); }
inline BaseType_t xSemaphoreTake(SemaphoreHandle_t s, uint32_t ms) {
  std::unique_lock<std::mutex> lock(s->mutex);
  if (!hostrtos::waitFor(s->changed, lock, ms, [s] { return s->available; })) return pdFALSE;
  s->available = false;
  return pdTRUE;
}
