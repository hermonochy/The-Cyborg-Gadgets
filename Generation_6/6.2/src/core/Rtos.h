#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <new>

namespace cyborg {

inline constexpr uint32_t waitForever = UINT32_MAX;

inline TickType_t toTicks(uint32_t milliseconds) {
  return milliseconds == waitForever ? portMAX_DELAY : pdMS_TO_TICKS(milliseconds);
}

inline void requireMade(const void* handle) {
  if (!handle) throw std::bad_alloc();
}

// Recursive, so a public method may call another public method of the same class.
class Mutex {
 public:
  Mutex() : handle(xSemaphoreCreateRecursiveMutex()) { requireMade(handle); }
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
  Signal() : handle(xSemaphoreCreateBinary()) { requireMade(handle); }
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
  explicit MessageQueue(size_t capacity) : handle(xQueueCreate(capacity, sizeof(T))) { requireMade(handle); }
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
  bool usesPsram = false;  // For its stack. FileService works from there; anything else that touches the flash does not.
};

// Runs body on a new task and deletes the task when body returns. Internal RAM is short once Wi-Fi and Bluetooth run, so
// only what must not wait for PSRAM, or writes to the flash by itself, has its stack there. May fail; the caller has to
// look.
[[nodiscard]] bool startTask(const TaskConfig& config, std::function<void()> body);

// A task that another one can halt or end at any moment, for programs that cannot be trusted to end by themselves.
// Its stack is in PSRAM, so it must not write to flash.
class ControlledTask {
 public:
  using Entry = void (*)(void* argument);

  ~ControlledTask() { kill(); }
  // entry must not own anything that has to be destroyed if the task may be killed while it runs.
  bool start(const TaskConfig& config, Entry entry, void* argument);
  bool isStarted() const { return handle != nullptr; }
  bool hasEnded() const { return ended; }
  void rest(uint32_t milliseconds);  // Halts it so that tasks of lower priority get a turn.
  // Also tidies up after one that has ended. Does nothing and returns false while busy is not zero.
  bool kill(const std::atomic<int>* busy = nullptr);

 private:
  static void run(void* self);

  TaskHandle_t handle = nullptr;
  StaticTask_t* control = nullptr;
  StackType_t* stack = nullptr;
  Entry body = nullptr;
  void* parameter = nullptr;
  std::atomic<bool> ended{false};
};

// Whether the calling task has less than this many bytes of stack left. For work whose nesting depends on what it is given.
bool isStackBelow(size_t bytes);
void sleepMs(uint32_t milliseconds);
// Call often from long calculations. Now and then it gives lower-priority tasks a turn, so that saving files goes on
// and the idle watchdog of core 0 stays quiet.
void breathe();
uint32_t uptimeMs();
int64_t uptimeUs();

}  // namespace cyborg
