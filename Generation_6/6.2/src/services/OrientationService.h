#pragma once

#include <functional>

#include "../core/EventBus.h"
#include "../hardware/PixelRotation.h"
#include "MotionService.h"
#include "SettingsService.h"

namespace cyborg {

// What a page may ask for while it is in front. Leaving the page brings the user's own choice back.
enum class OrientationLock : uint8_t {
  None,
  Portrait,
  Landscape,       // Either way round, following the watch.
  SteadyLandscape, // The way round it had when the page opened: for games that are played by tilting.
  Current,
};

// Decides which way up the screen is drawn, from the settings, the page in front and the motion sensor.
class OrientationService {
 public:
  OrientationService(EventBus& eventBus, SettingsService& settingsService, MotionService& motionService)
      : events(eventBus), settings(settingsService), motion(motionService) {}

  void begin(std::function<void(ScreenOrientation)> whenTurned);

  ScreenOrientation current() const { return shown; }
  void setPageLock(OrientationLock lock);
  void chooseMode(RotationMode mode);  // Locked keeps the present orientation.

 private:
  void update();
  ScreenOrientation wanted() const;
  ScreenOrientation nearestLandscape() const;

  EventBus& events;
  SettingsService& settings;
  MotionService& motion;
  EventBus::Subscription subscription;
  std::function<void(ScreenOrientation)> turned;
  ScreenOrientation shown = ScreenOrientation::Portrait;
  ScreenOrientation sensed = ScreenOrientation::Portrait;
  ScreenOrientation steady = ScreenOrientation::Portrait;
  ScreenOrientation lastLandscape = ScreenOrientation::LeftEdgeUp;
  OrientationLock pageLock = OrientationLock::None;
  bool isScreenOn = true;
};

}  // namespace cyborg
