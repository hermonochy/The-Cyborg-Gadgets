#include "Vibrator.h"

#include <Arduino.h>
#include <esp_timer.h>

#include <algorithm>

#include "../config/Board.h"

namespace cyborg {

namespace {

constexpr uint16_t longestPulseMs = 250;  // The limit used by Waveshare's own firmware.

}  // namespace

bool Vibrator::begin() {
  pinMode(board::motor, OUTPUT);
  digitalWrite(board::motor, LOW);
  esp_timer_create_args_t arguments = {};
  arguments.callback = [](void*) { digitalWrite(board::motor, LOW); };
  arguments.name = "motor";
  return esp_timer_create(&arguments, &timer) == ESP_OK;
}

void Vibrator::pulse(uint16_t milliseconds) {
  if (!timer) return;
  esp_timer_stop(timer);
  digitalWrite(board::motor, HIGH);
  esp_timer_start_once(timer, static_cast<uint64_t>(std::min(milliseconds, longestPulseMs)) * 1000);
}

}  // namespace cyborg
