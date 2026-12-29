#include "OrientationService.h"

namespace cyborg {

void OrientationService::begin(std::function<void(ScreenOrientation)> whenTurned) {
  turned = std::move(whenTurned);
  subscription = events.subscribe([this](const Event& event) {
    switch (event.type) {
      case EventType::OrientationSensed:
        sensed = static_cast<ScreenOrientation>(event.value);
        if (isLandscape(sensed)) lastLandscape = sensed;
        update();
        break;
      case EventType::ScreenChanged:
        isScreenOn = event.value != 0;
        update();
        break;
      case EventType::SettingsChanged:
        update();
        break;
      default:
        break;
    }
  });
  update();
}

void OrientationService::setPageLock(OrientationLock lock) {
  if (lock == pageLock) return;
  pageLock = lock;
  steady = lock == OrientationLock::SteadyLandscape ? nearestLandscape() : shown;
  update();
}

void OrientationService::chooseMode(RotationMode mode) {
  settings.change([this, mode](SystemSettings& s) {
    s.rotationMode = mode;
    if (mode == RotationMode::Locked) s.lockedOrientation = shown;
  });
}

ScreenOrientation OrientationService::nearestLandscape() const { return isLandscape(shown) ? shown : lastLandscape; }

ScreenOrientation OrientationService::wanted() const {
  switch (pageLock) {
    case OrientationLock::Portrait:
      return ScreenOrientation::Portrait;
    case OrientationLock::Landscape:
      return lastLandscape;
    case OrientationLock::SteadyLandscape:
    case OrientationLock::Current:
      return steady;
    case OrientationLock::None:
      break;
  }
  switch (settings.get().rotationMode) {
    case RotationMode::Automatic:
      return sensed;
    case RotationMode::Locked:
      return settings.get().lockedOrientation;
    case RotationMode::Portrait:
      return ScreenOrientation::Portrait;
    case RotationMode::Landscape:
      break;
  }
  return lastLandscape;
}

void OrientationService::update() {
  const RotationMode mode = settings.get().rotationMode;
  const bool followsWatch = pageLock == OrientationLock::Landscape ||
                            (pageLock == OrientationLock::None && (mode == RotationMode::Automatic || mode == RotationMode::Landscape));
  // The sensor only runs while its answer can change something.
  motion.watchOrientation(isScreenOn && followsWatch);
  const ScreenOrientation next = wanted();
  if (next == shown) return;
  shown = next;
  if (turned) turned(shown);
}

}  // namespace cyborg
