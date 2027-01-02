#include "SleepControl.h"

#include <Arduino.h>
#include <driver/gpio.h>
#include <esp_sleep.h>
#include <esp_system.h>

#include "../config/Board.h"
#include "../core/Retained.h"

namespace cyborg::sleepcontrol {

namespace {

const gpio_num_t buttonPin = static_cast<gpio_num_t>(board::buttonPin);

}  // namespace

WakeReason startReason() {
  switch (esp_reset_reason()) {
    case ESP_RST_DEEPSLEEP:
      return esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_GPIO ? WakeReason::Button : WakeReason::Timer;
    case ESP_RST_SW:
    case ESP_RST_USB:
      return WakeReason::Restart;
    case ESP_RST_BROWNOUT:
      return WakeReason::BrownOut;
    case ESP_RST_PANIC:
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:
      return WakeReason::Crash;
    default:
      return WakeReason::PowerOn;
  }
}

WakeReason lightSleep(uint64_t durationUs, bool buttonMayWake) {
  Serial.flush();
  esp_sleep_enable_timer_wakeup(durationUs);
  if (buttonMayWake) {
    gpio_wakeup_enable(buttonPin, retained().buttonIsHighWhenTouched ? GPIO_INTR_HIGH_LEVEL : GPIO_INTR_LOW_LEVEL);
    esp_sleep_enable_gpio_wakeup();
  }
  esp_light_sleep_start();
  const bool isButton = esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_GPIO;
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
  if (buttonMayWake) {
    gpio_wakeup_disable(buttonPin);
    gpio_set_intr_type(buttonPin, GPIO_INTR_ANYEDGE);  // Waking has changed it.
  }
  return isButton ? WakeReason::Button : WakeReason::Timer;
}

void deepSleep(uint64_t durationUs, bool buttonMayWake) {
  Serial.flush();
  esp_sleep_enable_timer_wakeup(durationUs);
  if (buttonMayWake) esp_deep_sleep_enable_gpio_wakeup(1ULL << board::buttonPin, retained().buttonIsHighWhenTouched ? ESP_GPIO_WAKEUP_GPIO_HIGH : ESP_GPIO_WAKEUP_GPIO_LOW);
  esp_deep_sleep_start();
}

void restart() {
  Serial.flush();
  esp_restart();
}

bool isUsbConnected() {
#if ARDUINO_USB_CDC_ON_BOOT
  return HWCDC::isPlugged();
#else
  return false;
#endif
}

}  // namespace cyborg::sleepcontrol
