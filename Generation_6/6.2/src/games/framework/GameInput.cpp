#include "GameInput.h"

namespace cyborg {

namespace {

constexpr float longestTap = 0.3f;
constexpr float restSeconds = 0.2f;        // How long the neutral position is watched.
constexpr float longestWaitSeconds = 2.5f;  // For a hand that does not come to rest.
constexpr float samePositionDegrees = 12;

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
  begin(orientation, chosen);
  motion = service.isAvailable() ? &service : nullptr;
  if (motion) stream = motion->stream();
}

void TiltControl::begin(ScreenOrientation orientation, const TiltSettings& chosen) {
  settings = chosen;
  motion = nullptr;
  startWaiting();
  // The sensor's X axis points to the top edge of the upright watch, Y to its right edge.
  const Vec3 top = {1, 0, 0}, right = {0, 1, 0};
  switch (orientation) {
    case ScreenOrientation::Portrait:
      screenRight = right;
      break;
    case ScreenOrientation::LeftEdgeUp:
      screenRight = top;
      break;
    case ScreenOrientation::UpsideDown:
      screenRight = -right;
      break;
    case ScreenOrientation::RightEdgeUp:
      screenRight = -top;
      break;
  }
}

void TiltControl::calibrate() {
  hasNeutral = false;
  startWaiting();
}

void TiltControl::startWaiting() {
  isWaiting = true;
  waitedFor = gatheredFor = 0;
  gathered = {};
  axes = speed = {};
}

void TiltControl::update(float dt) {
  if (motion) follow(motion->attitude(), dt);
}

void TiltControl::follow(const Attitude& attitude, float dt) {
  if (isWaiting) {
    waitedFor += dt;
    const bool isLate = waitedFor > longestWaitSeconds;
    if (attitude.isKnown && ((attitude.isSteady && attitude.isSettled) || isLate)) {
      gathered += attitude.up;
      gatheredFor += dt;
    } else {
      gathered = {};
      gatheredFor = 0;
    }
    if (waitedFor > longestWaitSeconds + 1) isWaiting = false;  // The sensor does not answer.
    if (gatheredFor < restSeconds) return;
    isWaiting = false;
    const Vec3 held = gathered.normalized();
    if (hasNeutral && held.dot(neutral) > std::cos(toRadians(samePositionDegrees))) return;
    neutral = held;
    hasNeutral = true;
    // To the right and to the top as seen by the player, but level with the neutral position. Turning the watch like a
    // steering wheel and lowering one side then both count, whatever suits the way it is held.
    neutralRight = screenRight - neutral * neutral.dot(screenRight);
    if (neutralRight.length() < 0.35f) neutralRight = neutral.cross(Vec3{0, 0, -1});  // Standing on its side.
    neutralRight = neutralRight.normalized();
    neutralUp = neutral.cross(neutralRight);
    return;
  }
  if (!attitude.isKnown) return;
  const float along = std::max(0.05f, attitude.up.dot(neutral));
  const Vec2 wanted = {shaped(-std::atan2(attitude.up.dot(neutralRight), along)) * (settings.invertsSteer ? -1.0f : 1.0f), shaped(std::atan2(attitude.up.dot(neutralUp), along)) * (settings.invertsPitch ? -1.0f : 1.0f)};
  // Slow changes are smoothed a lot and quick ones hardly at all, so that the hand's trembling disappears without delay.
  const auto follow = [&](float& axis, float& rate, float target) {
    const float change = (target - axis) / std::max(dt, 0.001f);
    rate = mix(rate, change, easing(dt, 0.05f));
    const float hertz = 3.2f / settings.smoothness + std::fabs(rate) * 1.4f;
    axis = mix(axis, target, 1 - std::exp(-2 * pi * hertz * dt));
    if (target == 0 && std::fabs(axis) < 0.004f) axis = 0;
  };
  follow(axes.x, speed.x, wanted.x);
  follow(axes.y, speed.y, wanted.y);
}

float TiltControl::shaped(float angle) const {
  const float share = std::fabs(angle) * settings.sensitivity / toRadians(settings.profile.fullDegrees);
  if (share <= settings.deadZone) return 0;
  // Starts from zero at the edge of the dead zone, and gently, for fine corrections.
  const float past = std::min(1.0f, (share - settings.deadZone) / (1 - settings.deadZone)), fineness = settings.profile.fineness;
  return std::copysign(past * (1 - fineness + fineness * past), angle);
}

}  // namespace cyborg
