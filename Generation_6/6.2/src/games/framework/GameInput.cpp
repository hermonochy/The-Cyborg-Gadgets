#include "GameInput.h"

namespace cyborg {

namespace {

constexpr float longestTap = 0.3f;
constexpr float fullTilt = toRadians(25);
constexpr float accelerometerTrust = 1.6f;  // Per second. Corrects the gyroscope within about half a second.

Vec3 toVec3(const Vector3& v) { return {v.x, v.y, v.z}; }

}  // namespace

// ---- Touch ----

void TouchTracker::press(Vec2 position) {
  latest = position;
  wantsPress = true;
  wantsRelease = false;
}

void TouchTracker::move(Vec2 position) { latest = position; }
void TouchTracker::release() { wantsRelease = true; }

GameTouch TouchTracker::next(float dt, float unit) {
  state.pressed = state.released = state.tapped = false;
  state.swipe = Swipe::None;
  if (wantsPress) {
    wantsPress = false;
    state.isDown = state.pressed = true;
    state.start = state.position = swipeStart = latest;
    state.moved = {};
    state.heldFor = 0;
    return state;
  }
  if (!state.isDown) return state;
  state.moved = latest - state.position;
  state.position = latest;
  state.heldFor += dt;
  const Vec2 way = state.position - swipeStart;
  if (std::max(std::fabs(way.x), std::fabs(way.y)) > unit) {
    state.swipe = std::fabs(way.x) > std::fabs(way.y) ? way.x > 0 ? Swipe::Right : Swipe::Left : way.y > 0 ? Swipe::Down : Swipe::Up;
    swipeStart = state.position;
  }
  if (wantsRelease) {
    wantsRelease = false;
    state.isDown = false;
    state.released = true;
    state.tapped = state.heldFor < longestTap && (state.position - state.start).length() < unit;
  }
  return state;
}

void VirtualStick::update(const GameTouch& touch, const Box& zone) {
  if (touch.pressed && zone.contains(touch.position)) {
    active = true;
    base = touch.position;
  }
  if (!touch.isDown) active = false;
  if (!active) {
    deflection = {};
    return;
  }
  Vec2 way = touch.position - base;
  // The base follows a finger that has gone too far, so turning back takes effect at once.
  if (way.length() > reach) {
    base = touch.position - way.normalized() * reach;
    way = touch.position - base;
  }
  deflection = way / reach;
}

void VirtualStick::draw(Painter& painter, uint16_t color) const {
  if (!active) return;
  painter.drawCircle(base.x, base.y, reach, shade(color, 0.45f), 2);
  const Vec2 knob = base + deflection * reach;
  painter.fillCircle(knob.x, knob.y, reach * 0.36f, shade(color, 0.7f));
}

bool VirtualButton::update(const GameTouch& touch) {
  const bool isInside = circlesTouch(touch.position, 0, center, radius * 1.2f);
  const bool wasDown = down;
  down = touch.isDown && isInside && (wasDown || touch.pressed);
  return down && !wasDown;
}

void VirtualButton::draw(Painter& painter, uint16_t color, const lv_font_t* font) const {
  down ? painter.fillCircle(center.x, center.y, radius, shade(color, 0.5f)) : painter.drawCircle(center.x, center.y, radius, shade(color, 0.6f), 2);
  painter.text(static_cast<int>(center.x), static_cast<int>(center.y) - font->line_height / 2, label, font, color, Align::Center);
}

// ---- Tilt ----

void TiltControl::begin(MotionService& service, ScreenOrientation orientation, const TiltSettings& chosen) {
  settings = chosen;
  hasEstimate = false;
  axes = {};
  calibrate();
  // The sensor's X axis points to the top edge of the upright watch, Y to its right edge.
  const Vec3 top = {1, 0, 0}, right = {0, 1, 0};
  switch (orientation) {
    case ScreenOrientation::Portrait:
      screenUp = top, screenRight = right;
      break;
    case ScreenOrientation::LeftEdgeUp:
      screenUp = -right, screenRight = top;
      break;
    case ScreenOrientation::UpsideDown:
      screenUp = -top, screenRight = -right;
      break;
    case ScreenOrientation::RightEdgeUp:
      screenUp = right, screenRight = -top;
      break;
  }
  motion = service.isAvailable() ? &service : nullptr;
  if (motion) stream = motion->stream();
}

void TiltControl::update(float dt) {
  if (!motion) return;
  const MotionSample sample = motion->latest();
  feed(sample.acceleration, sample.rotation, dt);
}

void TiltControl::feed(const Vector3& accelerationG, const Vector3& degreesPerSecond, float dt) {
  const Vec3 measured = toVec3(accelerationG);
  const float strength = measured.length();
  if (strength < 0.05f) return;  // No sample yet.
  if (!hasEstimate) {
    upwards = measured / strength;
    hasEstimate = true;
  }
  // Directions fixed to the world turn against the watch when seen from the watch.
  const Vec3 rate = toVec3(degreesPerSecond) * (pi / 180);
  upwards += upwards.cross(rate) * dt;
  // Shaking and knocks change the length of the reading. It then says little about which way is up.
  const float trust = std::clamp(1 - std::fabs(strength - 1) * 3, 0.0f, 1.0f) * accelerometerTrust * dt;
  upwards = mix(upwards, measured / strength, std::min(1.0f, trust)).normalized();

  const Vec3 screenOut = {0, 0, -1};
  const float along = upwards.dot(screenUp), out = upwards.dot(screenOut);
  const Vec2 held = {-std::atan2(upwards.dot(screenRight), std::hypot(along, out)), std::atan2(along, out)};
  if (calibrationLeft > 0) {
    if (calibrationLeft == calibrationSamples) neutralSum = {};
    // Averaged as differences, because the angles may wrap around.
    if (calibrationLeft == calibrationSamples) neutral = held;
    neutralSum += {held.x - neutral.x, wrapAngle(held.y - neutral.y)};
    if (--calibrationLeft == 0) neutral += neutralSum / calibrationSamples;
    axes = {};
    return;
  }
  const Vec2 wanted = {shaped(held.x - neutral.x), shaped(wrapAngle(held.y - neutral.y)) * (settings.invertsPitch ? -1.0f : 1.0f)};
  axes = mix(axes, wanted, easing(dt, 0.03f));
}

float TiltControl::shaped(float angle) const {
  const float share = std::fabs(angle) * settings.sensitivity / fullTilt;
  if (share <= settings.deadZone) return 0;
  // Starts from zero at the edge of the dead zone, and gently, for fine corrections.
  const float past = std::min(1.0f, (share - settings.deadZone) / (1 - settings.deadZone));
  return std::copysign(past * (0.6f + 0.4f * past), angle);
}

}  // namespace cyborg
