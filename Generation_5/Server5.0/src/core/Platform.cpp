#include "Platform.h"

#include <Arduino.h>
#include <esp_random.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>

namespace cyborg {

uint32_t uptimeMs() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }
uint64_t uptimeUs() { return static_cast<uint64_t>(esp_timer_get_time()); }
void fillRandom(void* target, size_t length) { esp_fill_random(target, length); }
void writeToSerial(const char* text) { Serial.print(text); }
int readFromSerial() { return Serial.read(); }

void feedWatchdog() {
  constexpr uint32_t limitMs = 20'000;  // Longer than a dying SD card can take to answer.
  static const bool isWatched = [] {
    const esp_task_wdt_config_t config{.timeout_ms = limitMs, .idle_core_mask = 0, .trigger_panic = true};
    esp_task_wdt_reconfigure(&config);
    return esp_task_wdt_add(nullptr) == ESP_OK;
  }();
  if (isWatched) esp_task_wdt_reset();
}

void Signal::begin() { waiter = xTaskGetCurrentTaskHandle(); }
void Signal::wait(uint32_t longestMs) { ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(longestMs)); }

void Signal::raise() {
  if (waiter) xTaskNotifyGive(static_cast<TaskHandle_t>(waiter));
}

void Signal::raiseFromInterrupt() {
  BaseType_t mustSwitch = pdFALSE;
  if (waiter) vTaskNotifyGiveFromISR(static_cast<TaskHandle_t>(waiter), &mustSwitch);
  portYIELD_FROM_ISR(mustSwitch);
}

}  // namespace cyborg
