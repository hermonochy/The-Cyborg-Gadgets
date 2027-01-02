#pragma once

#include <functional>
#include <string>

#include "../core/EventBus.h"
#include "../core/JobRunner.h"
#include "SettingsService.h"

namespace cyborg {

// Keeps strangers out of a watch they have picked up. Not out of its memory: whoever opens the watch and reads the
// flash finds everything there unencrypted.
class LockService {
 public:
  static constexpr size_t shortestPin = 4, longestPin = 10;

  LockService(EventBus& eventBus, JobRunner& jobRunner, SettingsService& settingsService) : events(eventBus), jobs(jobRunner), settings(settingsService) {}

  void begin();  // Locked after every start.

  bool hasPin() const { return isSet; }
  bool isLocked() const { return locked; }
  void setPin(const std::string& pin, std::function<void()> whenDone);
  void removePin();

  void lock();
  void noteScreenOff();
  void lockIfDue();  // Before the screen shows anything.

  // Says nothing while there is a wait. Each wrong PIN after the first few makes the next wait longer.
  void tryPin(const std::string& pin, std::function<void(bool isRight)> whenDone);
  uint32_t secondsToWait() const;
  bool isChecking() const { return checking; }

 private:
  void saveFailures() const;
  void setWait();

  EventBus& events;
  JobRunner& jobs;
  SettingsService& settings;
  bool isSet = false;
  bool locked = false;
  bool checking = false;
  bool isScreenOff = false;
  uint32_t screenOffAtMs = 0;
  uint16_t failures = 0;
  bool mustWait = false;
  uint32_t waitUntilMs = 0;
};

}  // namespace cyborg
