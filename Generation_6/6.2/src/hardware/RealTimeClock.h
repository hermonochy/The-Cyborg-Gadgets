#pragma once

#include <cstdint>
#include <memory>

#include "I2cBus.h"

class SensorPCF85063;

namespace cyborg {

// PCF85063, always holding UTC. It runs from the power chip's RTC supply, so it keeps time while the
// ESP32 is off for as long as the battery lasts.
class RealTimeClock {
 public:
  explicit RealTimeClock(I2cBus& i2cBus);
  ~RealTimeClock();

  bool begin();
  bool read(int64_t& utcSeconds);  // False when the clock is missing or has lost its time.
  void write(int64_t utcSeconds);

 private:
  I2cBus& bus;
  std::unique_ptr<SensorPCF85063> chip;
};

}  // namespace cyborg
