#include "TimerService.h"

#include <algorithm>
#include <cstdio>

namespace cyborg {

namespace {

constexpr const char* timerStore = "timer";
constexpr const char* stopwatchStore = "stopwatch";
constexpr int64_t lateFinishMs = 600000;

}  // namespace

std::string formatDuration(int64_t milliseconds, bool withHundredths) {
  const int64_t total = milliseconds / 1000;
  const int hours = static_cast<int>(total / 3600), minutes = static_cast<int>(total / 60 % 60), seconds = static_cast<int>(total % 60);
  char text[32];
  int length = hours > 0 ? snprintf(text, sizeof(text), "%d:%02d:%02d", hours, minutes, seconds)
                         : snprintf(text, sizeof(text), "%02d:%02d", minutes, seconds);
  if (withHundredths) snprintf(text + length, sizeof(text) - length, ".%02d", static_cast<int>(milliseconds % 1000 / 10));
  return text;
}

TimerService::TimerService(EventBus& eventBus, Scheduler& deadlineScheduler, TimeService& timeService,
                           NotificationService& notificationService, JsonStore& jsonStore)
    : events(eventBus), scheduler(deadlineScheduler), time(timeService), notifications(notificationService), store(jsonStore) {}

void TimerService::begin() {
  JsonDocument document(LargeJsonAllocator::instance());
  if (store.load(timerStore, document)) {
    duration = std::max<uint32_t>(1, document["duration"] | 300u);
    timerState = static_cast<RunState>(std::min(2, document["state"] | 0));
    pausedRemainingMs = document["remaining"] | static_cast<int64_t>(0);
    if (timerState == RunState::Running) {
      const int64_t remaining = (document["endsUtc"] | static_cast<int64_t>(0)) - time.nowUtcMs();
      endsAtUs = uptimeUs() + remaining * 1000;
      if (remaining < -lateFinishMs) timerState = RunState::Idle;
    }
  }
  scheduler.add([this](int64_t nowMs) { return timerState == RunState::Running ? nowMs + std::max<int64_t>(0, remainingMs()) : noDeadline; },
                [this](int64_t) { finish(); }, true);
  subscription = events.subscribe([this](const Event& event) {
    if (event.type == EventType::TimeChanged && timerState == RunState::Running) changed();
  });
}

int64_t TimerService::remainingMs() const {
  switch (timerState) {
    case RunState::Running:
      return std::max<int64_t>(0, (endsAtUs - uptimeUs() + 999) / 1000);
    case RunState::Paused:
      return pausedRemainingMs;
    case RunState::Idle:
      break;
  }
  return static_cast<int64_t>(duration) * 1000;
}

void TimerService::start(uint32_t durationSeconds) {
  duration = std::max<uint32_t>(1, durationSeconds);
  endsAtUs = uptimeUs() + static_cast<int64_t>(duration) * 1000000;
  timerState = RunState::Running;
  changed();
}

void TimerService::pause() {
  if (timerState != RunState::Running) return;
  pausedRemainingMs = remainingMs();
  timerState = RunState::Paused;
  changed();
}

void TimerService::resume() {
  if (timerState != RunState::Paused) return;
  endsAtUs = uptimeUs() + pausedRemainingMs * 1000;
  timerState = RunState::Running;
  changed();
}

void TimerService::reset() {
  timerState = RunState::Idle;
  changed();
}

void TimerService::finish() {
  if (timerState != RunState::Running || remainingMs() > 0) return;
  timerState = RunState::Idle;
  Alert alert;
  alert.kind = AlertKind::Timer;
  alert.title = "Timer";
  alert.message = formatDuration(static_cast<int64_t>(duration) * 1000) + " is up";
  notifications.raise(std::move(alert));
  changed();
}

void TimerService::changed() {
  JsonDocument document(LargeJsonAllocator::instance());
  document["duration"] = duration;
  document["state"] = static_cast<int>(timerState);
  document["remaining"] = remainingMs();
  document["endsUtc"] = time.nowUtcMs() + remainingMs();
  store.save(timerStore, document);
  scheduler.invalidate();
  events.post({EventType::TimerChanged});
}

void StopwatchService::begin() {
  JsonDocument document(LargeJsonAllocator::instance());
  if (!store.load(stopwatchStore, document)) return;
  watchState = static_cast<RunState>(std::min(2, document["state"] | 0));
  accumulatedMs = document["elapsed"] | static_cast<int64_t>(0);
  if (watchState == RunState::Running) {
    accumulatedMs += std::max<int64_t>(0, time.nowUtcMs() - (document["savedUtc"] | static_cast<int64_t>(0)));
    startedAtUs = uptimeUs();
  }
  for (const JsonVariantConst lapTime : document["laps"].as<JsonArrayConst>()) lapTimes.push_back(lapTime.as<int64_t>());
}

int64_t StopwatchService::elapsedMs() const {
  return watchState == RunState::Running ? accumulatedMs + (uptimeUs() - startedAtUs) / 1000 : accumulatedMs;
}

void StopwatchService::start() {
  if (watchState == RunState::Running) return;
  startedAtUs = uptimeUs();
  watchState = RunState::Running;
  changed();
}

void StopwatchService::pause() {
  if (watchState != RunState::Running) return;
  accumulatedMs = elapsedMs();
  watchState = RunState::Paused;
  changed();
}

void StopwatchService::reset() {
  watchState = RunState::Idle;
  accumulatedMs = 0;
  lapTimes.clear();
  changed();
}

bool StopwatchService::lap() {
  if (watchState != RunState::Running || lapTimes.size() >= maximumLaps) return false;
  lapTimes.push_back(elapsedMs());
  changed();
  return true;
}

void StopwatchService::changed() {
  JsonDocument document(LargeJsonAllocator::instance());
  document["state"] = static_cast<int>(watchState);
  document["elapsed"] = elapsedMs();
  document["savedUtc"] = time.nowUtcMs();
  JsonArray items = document["laps"].to<JsonArray>();
  for (const int64_t lapTime : lapTimes) items.add(lapTime);
  store.save(stopwatchStore, document);
  events.post({EventType::StopwatchChanged});
}

}  // namespace cyborg
