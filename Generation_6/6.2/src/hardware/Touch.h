#pragma once

#include <cstdint>
#include <functional>

#include "I2cBus.h"

namespace cyborg {

struct TouchPoint {
  int16_t x = 0;
  int16_t y = 0;
};

// Boards ship with either a FocalTech FT3168/FT6146 or a Hynitron CST820B. Both report the contact
// count and the first point in registers 0x02-0x06.
class Touch {
 public:
  explicit Touch(I2cBus& i2cBus) : bus(i2cBus) {}

  bool begin(std::function<void()> whenTouched);
  bool read(TouchPoint& point);  // True while a finger is down.
  void setLowPower(bool enabled);
  void hibernate();  // Only a reset, as in begin(), ends this.
  const char* controllerName() const;

 private:
  static void handleInterrupt(void* context);

  I2cBus& bus;
  std::function<void()> touched;
  uint8_t address = 0;
  volatile bool pending = false;
  volatile uint32_t lastInterruptMs = 0;
};

}  // namespace cyborg
