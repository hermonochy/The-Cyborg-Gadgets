#pragma once
#include "FreeRTOS.h"
inline QueueHandle_t xQueueCreate(size_t capacity, size_t itemBytes) {
  auto* queue = new hostrtos::Queue;
  queue->capacity = capacity;
  queue->itemBytes = itemBytes;
  return queue;
}
inline void vQueueDelete(QueueHandle_t q) { delete q; }
inline BaseType_t xQueueSend(QueueHandle_t q, const void* item, uint32_t ms) {
  std::unique_lock<std::mutex> lock(q->mutex);
  if (!hostrtos::waitFor(q->changed, lock, ms, [q] { return q->items.size() < q->capacity; })) return pdFALSE;
  const auto* bytes = static_cast<const uint8_t*>(item);
  q->items.emplace_back(bytes, bytes + q->itemBytes);
  q->changed.notify_all();
  return pdTRUE;
}
inline BaseType_t xQueueReceive(QueueHandle_t q, void* item, uint32_t ms) {
  std::unique_lock<std::mutex> lock(q->mutex);
  if (!hostrtos::waitFor(q->changed, lock, ms, [q] { return !q->items.empty(); })) return pdFALSE;
  std::memcpy(item, q->items.front().data(), q->itemBytes);
  q->items.pop_front();
  q->changed.notify_all();
  return pdTRUE;
}
