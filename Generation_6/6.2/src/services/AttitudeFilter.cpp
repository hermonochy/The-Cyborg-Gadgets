#include "AttitudeFilter.h"

#include <algorithm>
#include <cmath>

namespace cyborg {

namespace {

constexpr float radians = 3.14159265f / 180;
constexpr float trustWithGyroscope = 2.2f, trustAlone = 8, trustAtStart = 14;  // Per second.
constexpr float startSeconds = 0.35f;
constexpr float errorLearning = 0.35f;            // How quickly a lasting disagreement becomes part of the resting error.
constexpr float largestError = 40;                // Degrees per second.
constexpr float quietShaking = 0.06f, quietTurning = 16;  // g and degrees per second, around their mean.
constexpr float restSeconds = 0.3f;
constexpr float enoughMovement = 0.2f;            // Radians per second, before the two halves are compared.

float settling(float dt, float seconds) { return 1 - std::exp(-dt / seconds); }

}  // namespace

void AttitudeFilter::reset() {
  // What has been learned about the gyroscope stays true.
  const Vec3 known = bias;
  const float trust = gyroTrust;
  *this = {};
  bias = known;
  gyroTrust = trust;
}

void AttitudeFilter::watchForRest(Vec3 acceleration, Vec3 rotation, float dt) {
  const float share = settling(dt, 0.15f);
  if (runningFor <= dt) meanAcceleration = acceleration, meanRotation = rotation;
  spreadAcceleration += ((acceleration - meanAcceleration).lengthSquared() - spreadAcceleration) * share;
  spreadRotation += ((rotation - meanRotation).lengthSquared() - spreadRotation) * share;
  meanAcceleration = mix(meanAcceleration, acceleration, share);
  meanRotation = mix(meanRotation, rotation, share);
  const bool isQuiet = runningFor > 0.12f && spreadAcceleration < quietShaking * quietShaking && spreadRotation < quietTurning * quietTurning;
  steadyFor = isQuiet && (meanRotation - bias).length() < 14 ? steadyFor + dt : 0;

  // A slow, even turn also looks quiet. Then the direction of down moves, and nothing is learned from it.
  const Vec3 direction = meanAcceleration.normalized();
  if (!isQuiet || restingDirection.dot(direction) < std::cos(1.2f * radians)) {
    restingDirection = direction;
    restingRotation = {};
    restedFor = 0;
    return;
  }
  restedFor += dt;
  restingRotation = mix(restingRotation, rotation, dt / std::min(restedFor, 2.0f));
  if (restedFor < restSeconds) return;
  bias = mix(bias, restingRotation, settling(dt, 0.06f));
  settledFor += dt;
}

void AttitudeFilter::compareHalves(Vec3 measured, Vec3 rate, float dt) {
  // Both smoothed alike, so that trembling does not put them out of step.
  const float smoothing = settling(dt, 0.05f);
  const Vec3 before = slowMeasured;
  slowMeasured = mix(slowMeasured, measured, smoothing);
  slowExpected = mix(slowExpected, measured.cross(rate), smoothing);
  const float share = settling(dt, 6);
  agreement += ((slowMeasured - before).dot(slowExpected) / dt - agreement) * share;
  movement += (slowExpected.lengthSquared() - movement) * share;
  if (runningFor > 0.5f && spreadRotation == 0) gyroTrust = 0;  // A working sensor always shows some noise.
  if (movement < enoughMovement * enoughMovement) return;
  const float ratio = agreement / movement;
  // Turned the other way round, or not to be trusted at all.
  const float wanted = ratio > 0.3f ? 1.0f : ratio < -0.3f ? -1.0f : 0.0f;
  gyroTrust += (wanted - gyroTrust) * settling(dt, 0.5f);
}

void AttitudeFilter::feed(Vec3 acceleration, Vec3 rotation, float dt) {
  const float strength = acceleration.length();
  if (strength < 0.05f || !(dt > 0)) return;  // No sample yet.
  dt = std::min(dt, 0.1f);
  const Vec3 measured = acceleration / strength;
  if (!hasEstimate) {
    upwards = slowMeasured = measured;
    hasEstimate = true;
  }
  runningFor += dt;
  watchForRest(acceleration, rotation, dt);

  const Vec3 rate = (rotation - bias) * radians;
  compareHalves(measured, rate, dt);
  // Directions fixed to the world turn against the watch when seen from the watch.
  const Vec3 predicted = (upwards + upwards.cross(rate) * (dt * gyroTrust)).normalized();

  // Shaking and knocks change the length of the reading. It then says little about which way is up.
  const float calm = std::clamp(1 - std::fabs(strength - 1) * 4, 0.0f, 1.0f);
  const float trust = runningFor < startSeconds ? trustAtStart : isSettled() ? trustAlone + (trustWithGyroscope - trustAlone) * std::fabs(gyroTrust) : trustAlone;
  upwards = mix(predicted, measured, std::min(1.0f, trust * calm * dt)).normalized();

  const Vec3 drift = measured.cross(predicted);
  if (runningFor > startSeconds && std::fabs(gyroTrust) > 0.5f) {
    bias -= drift * (errorLearning * calm * dt / radians * gyroTrust);
    if (bias.length() > largestError) bias = bias.normalized() * largestError;
  }
  // Someone who never holds still gets there too, only later.
  if (restedFor < restSeconds && drift.length() < 1.5f * radians) settledFor += dt * 0.2f;
}

}  // namespace cyborg
