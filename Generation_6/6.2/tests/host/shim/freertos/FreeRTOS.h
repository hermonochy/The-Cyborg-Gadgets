#pragma once
// The part of FreeRTOS that CyborgOS uses, on top of C++ threads, for running it on a PC.
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

using BaseType_t = int;
using UBaseType_t = unsigned;
using TickType_t = uint32_t;
using TaskHandle_t = void*;
#define pdTRUE 1
#define pdFALSE 0
#define pdPASS 1
#define portMAX_DELAY UINT32_MAX
#define pdMS_TO_TICKS(ms) (ms)
#define portYIELD_FROM_ISR() (void)0

namespace hostrtos {
struct Semaphore {
  std::mutex mutex;
  std::condition_variable changed;
  bool available = false;
  std::recursive_mutex recursive;
};
struct Queue {
  std::mutex mutex;
  std::condition_variable changed;
  size_t capacity, itemBytes;
  std::deque<std::vector<uint8_t>> items;
};
template <class Predicate>
bool waitFor(std::condition_variable& condition, std::unique_lock<std::mutex>& lock, uint32_t ms, Predicate predicate) {
  if (ms == portMAX_DELAY) {
    condition.wait(lock, predicate);
    return true;
  }
  return condition.wait_for(lock, std::chrono::milliseconds(ms), predicate);
}
}  // namespace hostrtos

using SemaphoreHandle_t = hostrtos::Semaphore*;
using QueueHandle_t = hostrtos::Queue*;
