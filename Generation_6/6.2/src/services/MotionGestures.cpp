#include "MotionGestures.h"

#include <cmath>

namespace cyborg {

namespace {

constexpr float degreesPerRadian = 57.29578f;
constexpr float flatThresholdG = 0.8f;
constexpr float viewingZ = -0.45f;     // Face up is -1 g on Z; allows about 60 degrees of tilt.
constexpr float viewingSideways = 0.6f;
constexpr uint32_t viewingHoldMs = 120;
constexpr float shakeThresholdG = 1.9f;
constexpr int shakesNeeded = 4;
constexpr uint32_t shakeWindowMs = 900;
constexpr uint32_t shakeQuietMs = 1200;
constexpr uint32_t faceHoldMs = 500;

}  // namespace

Orientation orientationFrom(const Vector3& g) {
  Orientation orientation;
  orientation.pitch = std::atan2(g.x, std::sqrt(g.y * g.y + g.z * g.z)) * degreesPerRadian;
  orientation.roll = std::atan2(g.y, std::sqrt(g.x * g.x + g.z * g.z)) * degreesPerRadian;
  orientation.isFaceUp = g.z < -flatThresholdG;
  orientation.isFaceDown = g.z > flatThresholdG;
  return orientation;
}

bool isViewingPosture(const Vector3& g) { return g.z < viewingZ && std::fabs(g.y) < viewingSideways && g.x > -0.35f; }

MotionGesture GestureDetector::sample(const Vector3& g, uint32_t nowMs) {
  const float magnitude = std::sqrt(g.x * g.x + g.y * g.y + g.z * g.z);

  const bool nowStrong = magnitude > shakeThresholdG;
  if (nowStrong && !strong) {
    if (shakes == 0 || nowMs - shakeStartedAt > shakeWindowMs) {
      shakes = 0;
      shakeStartedAt = nowMs;
    }
    if (++shakes >= shakesNeeded && (lastShakeAt == 0 || nowMs - lastShakeAt > shakeQuietMs)) {
      shakes = 0;
      lastShakeAt = nowMs;
      strong = nowStrong;
      return MotionGesture::Shake;
    }
  }
  strong = nowStrong;

  const Orientation orientation = orientationFrom(g);
  const int newFace = orientation.isFaceDown ? -1 : orientation.isFaceUp ? 1 : 0;
  if (newFace != face) {
    face = newFace;
    faceSince = nowMs;
  } else if (face != 0 && face != reportedFace && nowMs - faceSince >= faceHoldMs) {
    const bool first = reportedFace == 0;
    reportedFace = face;
    if (face < 0) return MotionGesture::FaceDown;
    if (!first) return MotionGesture::FaceUp;
  }

  if (isViewingPosture(g)) {
    if (viewingSince == 0) viewingSince = nowMs;
    if (wasLowered && nowMs - viewingSince >= viewingHoldMs) {
      wasLowered = false;
      return MotionGesture::WristRaise;
    }
  } else {
    viewingSince = 0;
    wasLowered = true;
  }
  return MotionGesture::None;
}

}  // namespace cyborg
