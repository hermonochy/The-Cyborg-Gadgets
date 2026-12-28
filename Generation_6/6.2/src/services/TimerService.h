#pragma once

#include <vector>

#include "../core/EventBus.h"
#include "../core/Scheduler.h"
#include "JsonStore.h"
#include "NotificationService.h"
#include "TimeService.h"

namespace cyborg {

enum class RunState : uint8_t { Idle, Running, Paused };

// Elapsed time comes from the monotonic clock, so changing the time of day does not disturb it.
// Wall-clock moments are saved as well, which lets both survive deep sleep and restarts.
class TimerService {
 public:
  TimerService(EventBus& eventBus, Scheduler& deadlineScheduler, TimeService& timeService, NotificationService& notificationService,
               JsonStore& jsonStore);

  void begin();

  void start(uint32_t durationSeconds);
  void pause();
  void resume();
  void reset();
  RunState state() const { return timerState; }
  uint32_t durationSeconds() const { return duration; }
  int64_t remainingMs() const;

 private:
  void finish();
  void changed();

  EventBus& events;
  Scheduler& scheduler;
  TimeService& time;
  NotificationService& notifications;
  JsonStore& store;
  EventBus::Subscription subscription;
  RunState timerState = RunState::Idle;
  uint32_t duration = 300;
  int64_t endsAtUs = 0;
  int64_t pausedRemainingMs = 0;
};

class StopwatchService {
 public:
  static constexpr size_t maximumLaps = 200;

  StopwatchService(EventBus& eventBus, TimeService& timeService, JsonStore& jsonStore) : events(eventBus), time(timeService), store(jsonStore) {}

  void begin();

  void start();  // Also resumes.
  void pause();
  void reset();
  bool lap();  // False when the list is full or the stopwatch is not running.
  RunState state() const { return watchState; }
  int64_t elapsedMs() const;
  const std::vector<int64_t>& laps() const { return lapTimes; }  // Elapsed time at each lap, oldest first.

 private:
  void changed();

  EventBus& events;
  TimeService& time;
  JsonStore& store;
  RunState watchState = RunState::Idle;
  int64_t startedAtUs = 0;
  int64_t accumulatedMs = 0;
  std::vector<int64_t> lapTimes;
};

std::string formatDuration(int64_t milliseconds, bool withHundredths = false);  // "1:02:03", "02:03.45"

}  // namespace cyborg
