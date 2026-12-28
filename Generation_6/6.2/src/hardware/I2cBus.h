#pragma once

#include <cstddef>
#include <cstdint>

#include "../core/Rtos.h"

namespace cyborg {

// Touch, IMU, RTC, power management and both audio codecs share one bus. Every driver locks it for
// the length of a logical operation, so multi-register sequences are never interleaved.
class I2cBus {
 public:
  bool begin();
  bool isPresent(uint8_t address);
  bool write(uint8_t address, uint8_t reg, uint8_t value);
  bool read(uint8_t address, uint8_t reg, uint8_t* data, size_t length);
  Mutex& mutex() { return busMutex; }

 private:
  Mutex busMutex;
};

}  // namespace cyborg
