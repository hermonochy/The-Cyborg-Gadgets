#pragma once

#include <cstdint>
#include <memory>

#include "I2cBus.h"

class XPowersAXP2101;

namespace cyborg {

enum class ChargePhase : uint8_t { NotCharging, Precharge, ConstantCurrent, ConstantVoltage, Full };

struct BatteryReading {
  bool available = false;  // The power chip answered.
  bool present = false;    // A battery is connected.
  bool usbPower = false;
  bool charging = false;
  uint8_t percent = 0;
  uint16_t millivolts = 0;
  float chipTemperature = 0;
  ChargePhase phase = ChargePhase::NotCharging;
};

// AXP2101. Its interrupt pin is not connected to the ESP32, so readings are polled.
class PowerChip {
 public:
  explicit PowerChip(I2cBus& i2cBus);
  ~PowerChip();

  bool begin();
  BatteryReading read();
  void powerOff();

 private:
  I2cBus& bus;
  std::unique_ptr<XPowersAXP2101> chip;
};

}  // namespace cyborg
