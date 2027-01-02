#pragma once

#include "../graphics/Vectors.h"

namespace cyborg {

// Finds out which way is up, in the sensor's axes, from both halves of the motion sensor. The gyroscope follows quick
// movements but reports a little rotation even at rest, and so would drift away; the accelerometer knows where down is
// but is fooled by every shake. The resting error of the gyroscope is measured all the time, first while the watch is
// held still and then from how far the two halves drift apart.
class AttitudeFilter {
 public:
  void reset();
  void feed(Vec3 accelerationG, Vec3 degreesPerSecond, float dt);

  bool isKnown() const { return hasEstimate; }
  Vec3 up() const { return upwards; }
  // Whether the watch has been held in one position for a moment. Hands are never completely still.
  bool isSteady() const { return steadyFor > 0.25f; }
  // Whether the estimate can be relied on: the resting error of the gyroscope is known.
  bool isSettled() const { return settledFor > 0.3f; }
  Vec3 gyroscopeError() const { return bias; }  // Degrees per second.
  float gyroscopeShare() const { return gyroTrust; }

 private:
  void watchForRest(Vec3 acceleration, Vec3 rotation, float dt);
  void compareHalves(Vec3 measured, Vec3 rate, float dt);

  Vec3 upwards;
  Vec3 bias;
  bool hasEstimate = false;
  float runningFor = 0;
  float steadyFor = 0, settledFor = 0;

  // The last moment, to see whether it was a quiet one.
  Vec3 meanAcceleration, meanRotation;
  float spreadAcceleration = 0, spreadRotation = 0;
  Vec3 restingDirection, restingRotation;
  float restedFor = 0;

  // Do both halves agree on which way things turn? If they do not, the gyroscope is left out.
  Vec3 slowMeasured, slowExpected;
  float agreement = 0, movement = 0;
  float gyroTrust = 1;
};

}  // namespace cyborg
