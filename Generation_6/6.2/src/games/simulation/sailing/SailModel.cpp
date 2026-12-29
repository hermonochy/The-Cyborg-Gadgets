#include "SailModel.h"

namespace cyborg {

namespace {

constexpr float airDensity = 1.22f, waterDensity = 1025;

float liftOf(float angle) {
  if (angle <= 0) return 0;
  if (angle < 0.38f) return 1.45f * std::sin(angle / 0.38f * pi / 2);
  return std::max(0.0f, 1.45f * std::cos((angle - 0.38f) / (pi / 2 - 0.38f) * pi / 2) * (1 - 0.18f * std::min(1.0f, (angle - 0.38f) / 0.2f)));
}

float dragOf(float angle) { return 0.045f + 1.25f * std::sin(std::clamp(angle, 0.0f, pi / 2)) * std::sin(std::clamp(angle, 0.0f, pi / 2)); }

float smoothWave(float value) { return std::sin(value) * 0.6f + std::sin(value * 2.3f + 1.7f) * 0.4f; }

}  // namespace

float WindField::strength(Vec2 place, float seconds) const {
  // Gusts drift along with the wind.
  const Vec2 moving = place - fromHeading(from + pi, speed * 0.8f * seconds);
  const auto shift = static_cast<float>(seed % 97);
  const float value = smoothWave(moving.x * 0.021f + shift) * smoothWave(moving.y * 0.017f + shift * 1.3f) + 0.5f * smoothWave((moving.x + moving.y) * 0.009f + shift * 0.7f);
  return std::max(0.25f, 1 + gusts * value);
}

Vec2 WindField::at(Vec2 place, float seconds) const {
  const float swing = 0.13f * std::sin(seconds * 0.021f + static_cast<float>(seed % 31)) + 0.06f * std::sin(seconds * 0.09f + place.x * 0.004f);
  return fromHeading(from + pi + swing, speed * strength(place, seconds));
}

void SailBoat::place(Vec2 where, float course) {
  position = where;
  velocity = {};
  heading = course;
  turning = heel = heeling = capsizedFor = 0;
  boom = 0;
  hasGybed = false;
}

float SailBoat::bestSheet() const {
  const float wanted = std::fabs(windAngle) - 0.36f;
  const float eased = std::fabs(heel) > 0.5f ? (std::fabs(heel) - 0.5f) * 1.6f : 0;  // Spill wind before the boat goes over.
  return std::clamp((wanted + eased - 0.09f) / 1.42f, 0.0f, 1.0f);
}

void SailBoat::step(const Controls& controls, Vec2 wind, float dt) {
  hasGybed = false;
  const Vec2 ahead = fromHeading(heading), right = {ahead.y, -ahead.x};
  if (capsizedFor > 0) {
    capsizedFor -= dt;
    velocity *= 1 - 0.8f * dt;
    position += velocity * dt;
    heel = capsizedFor < 1 ? heel * (1 - 3 * dt) : heel;
    if (capsizedFor <= 0) heel = heeling = capsizedFor = 0;
    return;
  }
  float surge = velocity.dot(ahead), sway = velocity.dot(right);

  // ---- Sail ----
  apparent = wind - velocity;
  const float strength = apparent.length();
  const float alongship = apparent.dot(ahead), athwart = apparent.dot(right);
  windAngle = std::atan2(-athwart, -alongship);
  const float side = windAngle >= 0 ? 1.0f : -1.0f;  // Where the wind comes from; the boom is on the other side.
  const float opening = std::min(sheetAngle(controls.sheet), std::fabs(windAngle));
  const float goal = -side * opening;
  const float rate = 2.2f + strength * 0.35f;
  if (boom * goal < 0 && std::fabs(boom) > 0.6f && std::fabs(goal) > 0.6f) {  // Before the wind, it crosses with a slam.
    hasGybed = true;
    heeling += -side * 0.05f * strength;
  }
  boom = hasGybed ? goal : approach(boom, goal, rate * dt);
  attack = boom * side > 0 ? 0 : std::fabs(windAngle) - std::fabs(boom);
  const float pressure = 0.5f * airDensity * strength * strength * sailArea * sailShare * std::cos(heel) * std::cos(heel);
  const Vec2 flow = strength > 0.01f ? Vec2{alongship, athwart} / strength : Vec2{};
  const Vec2 across = side > 0 ? Vec2{-flow.y, flow.x} : Vec2{flow.y, -flow.x};
  const Vec2 force = (across * liftOf(attack) + flow * dragOf(attack)) * pressure + flow * (0.5f * airDensity * strength * strength * 1.6f);  // The hull has some windage too.

  // ---- Water ----
  const float water = std::hypot(surge, sway);
  const float leeway = std::atan2(sway, std::max(0.25f, std::fabs(surge)));
  const float keel = 0.5f * waterDensity * water * water * 0.62f * std::clamp(4.6f * leeway, -1.15f, 1.15f) + 1300 * sway * std::fabs(sway) + 60 * sway;
  // Friction first; then the boat's own waves hold it back, until with enough drive it rides over them.
  const float speed = std::fabs(surge), waves = speed > 2.1f ? 62 * (speed - 2.1f) * (speed - 2.1f) / (1 + 0.16f * (speed - 2.1f) * (speed - 2.1f)) : 0;
  const float rudderDrag = 9 * std::fabs(controls.rudder) * speed;
  const float resistance = 13 * surge * speed + std::copysign(waves + rudderDrag + 60 * std::fabs(heel) * std::min(1.0f, speed / 3), surge);
  surge += (force.x - resistance - 0.5f * waterDensity * water * water * 0.62f * 0.07f * leeway * leeway * 20) / mass * dt;
  sway += (force.y - keel) / (mass * 1.6f) * dt;

  // The rudder needs water flowing past it and works the other way round when the boat drifts backwards; wagging it
  // helps a little at any speed. A heeled boat turns towards the wind by itself.
  const float bite = 0.62f * surge * speed / (1 + 0.16f * speed) + 0.13f;
  const float wanted = controls.rudder * bite * 0.62f - 0.10f * heel * std::min(1.5f, speed);
  turning += (wanted - turning * (0.55f + 0.55f * speed)) * dt * 2.4f;

  // ---- Heel ----
  const float righting = mass * 9.81f * 0.62f * std::sin(heel) * (1 - 0.35f * heel * heel), crew = 80 * 9.81f * 1.05f * controls.hike * std::cos(heel) * std::clamp(heel * 5, -1.0f, 1.0f);
  const float moment = force.y * 2.7f * std::cos(heel) - righting - crew - 1500 * heeling;
  heeling += moment / 1500 * dt;
  heel += heeling * dt;
  if (std::fabs(heel) > 1.35f) {
    heel = std::copysign(1.5f, heel);
    capsizedFor = 7;
    ++capsizes;
  }

  velocity = ahead * surge + right * sway;
  heading = wrapAngle(heading + turning * dt);
  position += velocity * dt;
}

}  // namespace cyborg
