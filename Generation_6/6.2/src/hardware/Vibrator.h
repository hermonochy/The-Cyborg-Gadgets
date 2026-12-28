#pragma once

#include <cstdint>

struct esp_timer;

namespace cyborg {

// The vibration motor output on GPIO18. The board has pads for a motor; without one fitted this is silent.
class Vibrator {
 public:
  bool begin();
  void pulse(uint16_t milliseconds);

 private:
  esp_timer* timer = nullptr;
};

}  // namespace cyborg
