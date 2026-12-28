#pragma once

#include <cstdint>

#include "../hardware/Imu.h"

namespace cyborg {

enum class MotionGesture : uint8_t { None, WristRaise, Shake, FaceDown, FaceUp };

struct Orientation {
  float pitch = 0;  // Degrees; positive with the top edge raised.
  float roll = 0;   // Degrees; positive with the right edge raised.
  bool isFaceUp = false;
  bool isFaceDown = false;
};

Orientation orientationFrom(const Vector3& accelerationG);

// True when the display is turned towards a wearer looking down at a raised wrist.
bool isViewingPosture(const Vector3& accelerationG);

// Finds gestures in a steady stream of accelerometer samples.
class GestureDetector {
 public:
  MotionGesture sample(const Vector3& accelerationG, uint32_t nowMs);
  void reset() { *this = GestureDetector(); }

 private:
  uint32_t viewingSince = 0;
  uint32_t shakeStartedAt = 0;
  uint32_t faceSince = 0;
  uint32_t lastShakeAt = 0;
  int shakes = 0;
  int face = 0;
  int reportedFace = 0;
  bool wasLowered = false;
  bool strong = false;
};

}  // namespace cyborg
