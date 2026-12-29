#pragma once

#include <cstdint>

#include "../hardware/Imu.h"
#include "../hardware/PixelRotation.h"

namespace cyborg {

// Decides which edge of the watch is up. The answer stays while the watch lies flat, moves quickly or is held
// between two orientations, so the screen turns once and never flutters.
class OrientationFilter {
 public:
  bool sample(const Vector3& accelerationG, uint32_t nowMs);  // True when current() has just changed.
  ScreenOrientation current() const { return known; }
  void reset() { samples = 0; }  // Forgets the movement, not the answer.

 private:
  ScreenOrientation known = ScreenOrientation::Portrait;
  ScreenOrientation candidate = ScreenOrientation::Portrait;
  uint32_t candidateSince = 0;
  uint32_t sampledAt = 0;
  Vector3 smooth;
  uint32_t samples = 0;
};

}  // namespace cyborg
