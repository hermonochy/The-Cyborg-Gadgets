#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <cstdint>
#include <functional>

namespace cyborg {

inline constexpr uint32_t waitForever = UINT32_MAX;

inline TickType_t toTicks(uint32_t milliseconds) {
  return milliseconds == waitForever ? portMAX_DELAY : pdMS_TO_TICKS(milliseconds);
}

// Recursive, so a public method may call another public method of the same class.
class Mutex {
 public:
  Mutex() : handle(xSemaphoreCreateRecursiveMutex()) {}
  ~Mutex() { vSemaphoreDelete(handle); }
  Mutex(const Mutex&) = delete;
  Mutex& operator=(const Mutex&) = delete;

  void lock() { xSemaphoreTakeRecursive(handle, portMAX_DELAY); }
  void unlock() { xSemaphoreGiveRecursive(handle); }

 private:
  SemaphoreHandle_t handle;
};

class LockGuard {
 public:
  explicit LockGuard(Mutex& guarded) : mutex(guarded) { mutex.lock(); }
  ~LockGuard() { mutex.unlock(); }
  LockGuard(const LockGuard&) = delete;
  LockGuard& operator=(const LockGuard&) = delete;

 private:
  Mutex& mutex;
};

class Signal {
 public:
  Signal() : handle(xSemaphoreCreateBinary()) {}
  ~Signal() { vSemaphoreDelete(handle); }
  Signal(const Signal&) = delete;
  Signal& operator=(const Signal&) = delete;

  void give() { xSemaphoreGive(handle); }
  bool take(uint32_t timeoutMs = waitForever) { return xSemaphoreTake(handle, toTicks(timeoutMs)) == pdTRUE; }
  void giveFromInterrupt() {
    BaseType_t woken = pdFALSE;
    xSemaphoreGiveFromISR(handle, &woken);
    if (woken) portYIELD_FROM_ISR();
  }

 private:
  SemaphoreHandle_t handle;
};

template <typename T>
class MessageQueue {
 public:
  explicit MessageQueue(size_t capacity) : handle(xQueueCreate(capacity, sizeof(T))) {}
  ~MessageQueue() { vQueueDelete(handle); }
  MessageQueue(const MessageQueue&) = delete;
  MessageQueue& operator=(const MessageQueue&) = delete;

  bool send(const T& item, uint32_t timeoutMs = waitForever) { return xQueueSend(handle, &item, toTicks(timeoutMs)) == pdTRUE; }
  bool receive(T& item, uint32_t timeoutMs = waitForever) { return xQueueReceive(handle, &item, toTicks(timeoutMs)) == pdTRUE; }

 private:
  QueueHandle_t handle;
};

// Core 0 also runs Wi-Fi, Bluetooth and the timer service; core 1 is reserved for the interface.
enum class Core : uint8_t { System = 0, Interface = 1 };

struct TaskConfig {
  const char* name;
  uint32_t stackBytes;
  UBaseType_t priority;
  Core core;
};

// Runs body on a new task and deletes the task when body returns. Stacks stay in internal RAM
// because tasks that write to flash must not have their stack in PSRAM.
bool startTask(const TaskConfig& config, std::function<void()> body);

void sleepMs(uint32_t milliseconds);
// Call often from long calculations. Now and then it gives lower-priority tasks a turn, so that saving files goes on
// and the idle watchdog of core 0 stays quiet.
void breathe();
uint32_t uptimeMs();
int64_t uptimeUs();

}  // namespace cyborg
