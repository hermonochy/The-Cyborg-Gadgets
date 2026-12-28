#include "I2cBus.h"

#include <Wire.h>

#include "../config/Board.h"
#include "../core/Log.h"

namespace cyborg {

bool I2cBus::begin() {
  LockGuard guard(busMutex);
  if (Wire.begin(board::i2cData, board::i2cClock, board::i2cFrequency)) return true;
  logError("i2c", "bus did not start");
  return false;
}

bool I2cBus::isPresent(uint8_t address) {
  LockGuard guard(busMutex);
  Wire.beginTransmission(address);
  return Wire.endTransmission() == 0;
}

bool I2cBus::write(uint8_t address, uint8_t reg, uint8_t value) {
  LockGuard guard(busMutex);
  Wire.beginTransmission(address);
  Wire.write(reg);
  Wire.write(value);
  return Wire.endTransmission() == 0;
}

bool I2cBus::read(uint8_t address, uint8_t reg, uint8_t* data, size_t length) {
  LockGuard guard(busMutex);
  Wire.beginTransmission(address);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(address, length) != length) return false;
  return Wire.readBytes(data, length) == length;
}

}  // namespace cyborg
