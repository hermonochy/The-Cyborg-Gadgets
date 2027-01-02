#include "Imu.h"

#include <Arduino.h>
#include <SensorQMI8658.hpp>
#include <Wire.h>

#include "../config/Board.h"
#include "../core/Log.h"

namespace cyborg {

Imu::Imu(I2cBus& i2cBus) : bus(i2cBus) {}
Imu::~Imu() = default;

bool Imu::begin(std::function<void()> whenMotionDetected) {
  motionDetected = std::move(whenMotionDetected);
  LockGuard guard(bus.mutex());
  auto candidate = std::make_unique<SensorQMI8658>();
  if (!candidate->begin(Wire, QMI8658_L_SLAVE_ADDRESS)) {
    logError("imu", "QMI8658 did not answer");
    return false;
  }
  chip = std::move(candidate);
  chip->powerDown();
  pinMode(board::imuInterrupt, INPUT);
  attachInterruptArg(board::imuInterrupt, handleInterrupt, this, RISING);
  return true;
}

void IRAM_ATTR Imu::handleInterrupt(void* context) {
  auto* imu = static_cast<Imu*>(context);
  if (imu->mode == Mode::WakeOnMotion && imu->motionDetected) imu->motionDetected();
}

void Imu::setMode(Mode newMode, uint8_t wakeThresholdMg) {
  if (!chip) return;
  LockGuard guard(bus.mutex());
  if (newMode == mode && newMode != Mode::WakeOnMotion) return;
  mode = Mode::Off;
  chip->reset();
  switch (newMode) {
    case Mode::Off:
      chip->powerDown();
      break;
    case Mode::AccelerometerOnly:
      chip->configAccelerometer(SensorQMI8658::ACC_RANGE_4G, SensorQMI8658::ACC_ODR_62_5Hz, SensorQMI8658::LPF_MODE_0);
      chip->enableAccelerometer();
      break;
    case Mode::Full:
      chip->configAccelerometer(SensorQMI8658::ACC_RANGE_4G, SensorQMI8658::ACC_ODR_250Hz, SensorQMI8658::LPF_MODE_2);
      chip->configGyroscope(SensorQMI8658::GYR_RANGE_512DPS, SensorQMI8658::GYR_ODR_224_2Hz, SensorQMI8658::LPF_MODE_3);
      chip->enableAccelerometer();
      chip->enableGyroscope();
      break;
    case Mode::WakeOnMotion:
      // INT1 idles low and toggles on motion, which suits both the rising-edge interrupt and active-high sleep wake-up.
      chip->configWakeOnMotion(wakeThresholdMg, SensorQMI8658::ACC_ODR_LOWPOWER_21Hz, SensorQMI8658::INTERRUPT_PIN_1, 0);
      break;
  }
  mode = newMode;
}

bool Imu::read(Vector3& acceleration, Vector3& rotation) {
  if (!chip || (mode != Mode::AccelerometerOnly && mode != Mode::Full)) return false;
  LockGuard guard(bus.mutex());
  if (!chip->getAccelerometer(acceleration.x, acceleration.y, acceleration.z)) return false;
  if (mode == Mode::Full) chip->getGyroscope(rotation.x, rotation.y, rotation.z);
  return true;
}

void Imu::clearInterrupt() {
  if (!chip) return;
  LockGuard guard(bus.mutex());
  chip->update();
}

}  // namespace cyborg
