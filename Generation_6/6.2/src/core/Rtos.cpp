#include "Rtos.h"

#include <esp_timer.h>

#include <memory>
#include <utility>

#include "Log.h"

namespace cyborg {

bool startTask(const TaskConfig& config, std::function<void()> body) {
  auto argument = std::make_unique<std::function<void()>>(std::move(body));
  const auto entry = [](void* parameter) {
    {
      std::unique_ptr<std::function<void()>> task(static_cast<std::function<void()>*>(parameter));
      (*task)();
    }
    vTaskDelete(nullptr);
  };
  const BaseType_t created = xTaskCreatePinnedToCore(entry, config.name, config.stackBytes, argument.get(), config.priority,
                                                     nullptr, static_cast<BaseType_t>(config.core));
  if (created != pdPASS) {
    logError("tasks", "could not start %s", config.name);
    return false;
  }
  argument.release();
  return true;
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
