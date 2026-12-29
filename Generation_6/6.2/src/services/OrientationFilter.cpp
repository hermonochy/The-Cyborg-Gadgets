#include "OrientationFilter.h"

#include <cmath>

namespace cyborg {

namespace {

constexpr float smoothingMs = 180;
constexpr float strongestShakeG = 0.45f;   // How far the length of the reading may be from 1 g.
constexpr float leastTiltG = 0.42f;        // About 25 degrees out of the horizontal.
constexpr float widestAngle = 0.61f;       // 35 degrees to either side, which leaves 20 between orientations where nothing changes.
constexpr uint32_t settleMs = 350;

}  // namespace

bool OrientationFilter::sample(const Vector3& g, uint32_t nowMs) {
  const float share = samples == 0 ? 1.0f : 1.0f - std::exp(-static_cast<float>(nowMs - sampledAt) / smoothingMs);
  sampledAt = nowMs;
  ++samples;
  smooth.x += share * (g.x - smooth.x);
  smooth.y += share * (g.y - smooth.y);
  smooth.z += share * (g.z - smooth.z);

  // X points to the top edge and Y to the right edge; the reading points up.
  const float inPlane = std::hypot(smooth.x, smooth.y);
  const float length = std::hypot(inPlane, smooth.z), rawLength = std::sqrt(g.x * g.x + g.y * g.y + g.z * g.z);
  const float along = std::fmax(std::fabs(smooth.x), std::fabs(smooth.y)), across = std::fmin(std::fabs(smooth.x), std::fabs(smooth.y));
  const bool isUsable = inPlane > leastTiltG && std::fabs(length - 1.0f) < strongestShakeG && std::fabs(rawLength - 1.0f) < strongestShakeG &&
                        std::atan2(across, along) < widestAngle;
  if (!isUsable) {
    candidate = known;
    return false;
  }
  const ScreenOrientation seen = std::fabs(smooth.x) >= std::fabs(smooth.y)
                                     ? (smooth.x > 0 ? ScreenOrientation::Portrait : ScreenOrientation::UpsideDown)
                                     : (smooth.y > 0 ? ScreenOrientation::RightEdgeUp : ScreenOrientation::LeftEdgeUp);
  if (seen != candidate) {
    candidate = seen;
    candidateSince = nowMs;
  }
  if (candidate == known || nowMs - candidateSince < settleMs) return false;
  known = candidate;
  return true;
}

}  // namespace cyborg
