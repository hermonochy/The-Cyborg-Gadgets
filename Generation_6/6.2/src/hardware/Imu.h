#pragma once

#include <cstdint>
#include <functional>
#include <memory>

#include "I2cBus.h"

class SensorQMI8658;

namespace cyborg {

struct Vector3 {
  float x = 0;
  float y = 0;
  float z = 0;
};

// QMI8658. From the board's silkscreen, seen from the front: X points to the top of the watch, Y to the
// right and Z into the wrist, so a watch lying face up reads about -1 g on Z.
class Imu {
 public:
  enum class Mode : uint8_t { Off, AccelerometerOnly, Full, WakeOnMotion };

  explicit Imu(I2cBus& i2cBus);
  ~Imu();

  bool begin(std::function<void()> whenMotionDetected);
  bool isAvailable() const { return chip != nullptr; }
  void setMode(Mode mode, uint8_t wakeThresholdMg = 200);
  bool read(Vector3& accelerationG, Vector3& rotationDegreesPerSecond);
  void clearInterrupt();

 private:
  static void handleInterrupt(void* context);

  I2cBus& bus;
  std::unique_ptr<SensorQMI8658> chip;
  std::function<void()> motionDetected;
  Mode mode = Mode::Off;
};

}  // namespace cyborg
