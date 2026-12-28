#include "SleepControl.h"

#include <Arduino.h>
#include <driver/gpio.h>
#include <driver/rtc_io.h>
#include <esp_sleep.h>

#include "../config/Board.h"
#include "../core/Log.h"
#include "../core/Rtos.h"
#include "Buttons.h"

namespace cyborg::sleepcontrol {

namespace {

constexpr uint32_t releaseTimeoutMs = 3000;

RTC_DATA_ATTR RetainedState retainedState;

struct WakePin {
  gpio_num_t pin;
  gpio_int_type_t wakeLevel;
  gpio_int_type_t normalInterrupt;
  WakeCause cause;
};

constexpr WakePin bootPin{GPIO_NUM_0, GPIO_INTR_LOW_LEVEL, GPIO_INTR_ANYEDGE, WakeCause::BootButton};
constexpr WakePin powerPin{GPIO_NUM_10, GPIO_INTR_HIGH_LEVEL, GPIO_INTR_ANYEDGE, WakeCause::PowerButton};
constexpr WakePin touchPin{GPIO_NUM_38, GPIO_INTR_LOW_LEVEL, GPIO_INTR_NEGEDGE, WakeCause::Touch};
constexpr WakePin motionPin{GPIO_NUM_21, GPIO_INTR_HIGH_LEVEL, GPIO_INTR_POSEDGE, WakeCause::Motion};
constexpr gpio_num_t pinsHeldHigh[] = {static_cast<gpio_num_t>(board::lcdReset), static_cast<gpio_num_t>(board::touchReset)};

static_assert(board::bootButton == 0 && board::powerButton == 10 && board::touchInterrupt == 38 && board::imuInterrupt == 21);

bool waitForButtonRelease() {
  const uint32_t startedAt = uptimeMs();
  while (Buttons::isDown(ButtonId::Boot) || Buttons::isDown(ButtonId::Power)) {
    if (uptimeMs() - startedAt > releaseTimeoutMs) return false;
    sleepMs(10);
  }
  sleepMs(40);
  return true;
}

// Sleep wake-up needs level interrupts, which would fire endlessly in the normal edge handlers.
void arm(const WakePin& wakePin) {
  gpio_intr_disable(wakePin.pin);
  gpio_wakeup_enable(wakePin.pin, wakePin.wakeLevel);
}

void disarm(const WakePin& wakePin) {
  gpio_wakeup_disable(wakePin.pin);
  gpio_set_intr_type(wakePin.pin, wakePin.normalInterrupt);
  gpio_intr_enable(wakePin.pin);
}

bool isActive(const WakePin& wakePin) {
  return gpio_get_level(wakePin.pin) == (wakePin.wakeLevel == GPIO_INTR_HIGH_LEVEL ? 1 : 0);
}

}  // namespace

RetainedState& retained() { return retainedState; }

WakeCause lightSleep(const WakeSources& sources) {
  if (!waitForButtonRelease()) return WakeCause::Unknown;
  const WakePin* active[4] = {&bootPin, &powerPin};
  size_t count = 2;
  if (sources.touch) active[count++] = &touchPin;
  if (sources.motion && !isActive(motionPin)) active[count++] = &motionPin;

  for (size_t index = 0; index < count; ++index) arm(*active[index]);
  esp_sleep_enable_gpio_wakeup();
  if (sources.timerMs > 0) esp_sleep_enable_timer_wakeup(sources.timerMs * 1000);

  Serial.flush();
  const esp_err_t result = esp_light_sleep_start();
  const esp_sleep_wakeup_cause_t reason = esp_sleep_get_wakeup_cause();

  WakeCause cause = WakeCause::Unknown;
  if (result == ESP_OK && reason == ESP_SLEEP_WAKEUP_TIMER) cause = WakeCause::Timer;
  if (result == ESP_OK && reason == ESP_SLEEP_WAKEUP_GPIO) {
    // Touch controllers may only pulse their line, so it is assumed when no other pin is active.
    cause = sources.touch ? WakeCause::Touch : WakeCause::Unknown;
    for (size_t index = 0; index < count; ++index) {
      if (isActive(*active[index])) {
        cause = active[index]->cause;
        break;
      }
    }
  }
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
  for (size_t index = 0; index < count; ++index) disarm(*active[index]);
  return cause;
}

bool deepSleep(const WakeSources& sources) {
  if (!waitForButtonRelease()) return false;
  uint64_t highPins = 1ULL << powerPin.pin;
  if (sources.motion && !isActive(motionPin)) highPins |= 1ULL << motionPin.pin;

  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
  if (esp_sleep_enable_ext0_wakeup(bootPin.pin, 0) != ESP_OK) return false;
  if (esp_sleep_enable_ext1_wakeup(highPins, ESP_EXT1_WAKEUP_ANY_HIGH) != ESP_OK) return false;
  if (sources.timerMs > 0) esp_sleep_enable_timer_wakeup(sources.timerMs * 1000);

  // Without a hold the reset lines would float and could restart the sleeping display and touch chips.
  for (const gpio_num_t pin : pinsHeldHigh) {
    gpio_set_level(pin, 1);
    gpio_hold_en(pin);
  }
  logInfo("sleep", "entering deep sleep, timer %llu ms", sources.timerMs);
  Serial.flush();
  esp_deep_sleep_start();
  return true;
}

WakeCause startupCause() {
  switch (esp_sleep_get_wakeup_cause()) {
    case ESP_SLEEP_WAKEUP_EXT0:
      return WakeCause::BootButton;
    case ESP_SLEEP_WAKEUP_EXT1:
      return (esp_sleep_get_ext1_wakeup_status() >> motionPin.pin) & 1 ? WakeCause::Motion : WakeCause::PowerButton;
    case ESP_SLEEP_WAKEUP_TIMER:
      return WakeCause::Timer;
    case ESP_SLEEP_WAKEUP_UNDEFINED:
      return WakeCause::PowerOn;
    default:
      return WakeCause::Unknown;
  }
}

void releaseHeldPins() {
  for (const gpio_num_t pin : pinsHeldHigh) gpio_hold_dis(pin);
  // The sleep code leaves these two routed to the RTC block, where digitalRead() cannot see them.
  rtc_gpio_deinit(bootPin.pin);
  rtc_gpio_deinit(powerPin.pin);
  rtc_gpio_deinit(motionPin.pin);
}

}  // namespace cyborg::sleepcontrol
