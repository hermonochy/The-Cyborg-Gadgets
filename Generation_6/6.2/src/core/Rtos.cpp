#include "Rtos.h"

#include <esp_heap_caps.h>
#include <esp_timer.h>

#include <memory>
#include <utility>

#include "InternalStack.h"
#include "Log.h"
#include "Memory.h"

namespace cyborg {

namespace {

// A task whose stack and control block are ours to free.
struct PsramTask {
  std::function<void()> body;
  HeapArray<StackType_t> stack;
  HeapArray<StaticTask_t> control;
  TaskHandle_t handle = nullptr;
};

void remove(void* argument) {
  const std::unique_ptr<PsramTask> task(static_cast<PsramTask*>(argument));
  while (eTaskGetState(task->handle) != eSuspended) sleepMs(1);
  vTaskDelete(task->handle);
}

bool startInPsram(const TaskConfig& config, std::function<void()> body) {
  auto task = std::make_unique<PsramTask>();
  task->body = std::move(body);
  task->stack = allocateLarge<StackType_t>(config.stackBytes);
  task->control = allocateFast<StaticTask_t>(1);
  if (!task->stack || !task->control) return false;
  const auto entry = [](void* parameter) {
    auto& self = *static_cast<PsramTask*>(parameter);
    self.handle = xTaskGetCurrentTaskHandle();
    self.body();
    self.body = nullptr;
    // A task cannot free the stack it stands on.
    internalstack::post(remove, &self);
    for (;;) vTaskSuspend(nullptr);
  };
  if (!xTaskCreateStaticPinnedToCore(entry, config.name, config.stackBytes, task.get(), config.priority, task->stack.get(), task->control.get(), static_cast<BaseType_t>(config.core))) return false;
  task.release();
  return true;
}

bool startInternally(const TaskConfig& config, std::function<void()> body) {
  auto argument = std::make_unique<std::function<void()>>(std::move(body));
  const auto entry = [](void* parameter) {
    {
      const std::unique_ptr<std::function<void()>> task(static_cast<std::function<void()>*>(parameter));
      (*task)();
    }
    vTaskDelete(nullptr);
  };
  if (xTaskCreatePinnedToCore(entry, config.name, config.stackBytes, argument.get(), config.priority, nullptr, static_cast<BaseType_t>(config.core)) != pdPASS) return false;
  argument.release();
  return true;
}

}  // namespace

bool startTask(const TaskConfig& config, std::function<void()> body) {
  const bool isStarted = config.usesPsram ? startInPsram(config, std::move(body)) : startInternally(config, std::move(body));
  if (!isStarted) logError("tasks", "could not start %s", config.name);
  return isStarted;
}

bool ControlledTask::start(const TaskConfig& config, Entry entry, void* argument) {
  kill();
  stack = static_cast<StackType_t*>(heap_caps_malloc(config.stackBytes, MALLOC_CAP_SPIRAM));
  control = static_cast<StaticTask_t*>(heap_caps_malloc(sizeof(StaticTask_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
  body = entry;
  parameter = argument;
  ended = false;
  if (stack && control) handle = xTaskCreateStaticPinnedToCore(run, config.name, config.stackBytes, this, config.priority, stack, control, static_cast<BaseType_t>(config.core));
  if (!handle) kill();
  return handle != nullptr;
}

void ControlledTask::run(void* self) {
  auto& task = *static_cast<ControlledTask*>(self);
  task.body(task.parameter);
  task.ended = true;
  // Whoever started it takes it down; a task cannot free the stack it stands on.
  for (;;) vTaskSuspend(nullptr);
}

void ControlledTask::rest(uint32_t milliseconds) {
  if (!handle || ended) return;
  vTaskSuspend(handle);
  sleepMs(milliseconds);
  vTaskResume(handle);
}

bool ControlledTask::kill(const std::atomic<int>* busy) {
  if (handle) {
    // Halted first, because a task that runs on the other core at this moment would only be removed later.
    vTaskSuspend(handle);
    sleepMs(5);
    if (busy && *busy != 0) {
      vTaskResume(handle);
      return false;
    }
    vTaskDelete(handle);
    sleepMs(5);
  }
  handle = nullptr;
  heap_caps_free(stack);
  heap_caps_free(control);
  stack = nullptr;
  control = nullptr;
  return true;
}

bool isStackBelow(size_t bytes) {
  const volatile uint8_t here = 0;
  const auto lowest = reinterpret_cast<uintptr_t>(pxTaskGetStackStart(nullptr));
  return lowest != 0 && reinterpret_cast<uintptr_t>(&here) < lowest + bytes;
}

void sleepMs(uint32_t milliseconds) { vTaskDelay(pdMS_TO_TICKS(milliseconds)); }

void breathe() {
  static constexpr uint32_t longestStretchMs = 300;
  thread_local uint32_t lastRestMs = 0;
  const uint32_t now = uptimeMs();
  if (now - lastRestMs < longestStretchMs) return;
  sleepMs(2);
  lastRestMs = uptimeMs();
}

uint32_t uptimeMs() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }

int64_t uptimeUs() { return esp_timer_get_time(); }

}  // namespace cyborg
