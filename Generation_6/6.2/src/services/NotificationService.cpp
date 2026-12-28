#include "NotificationService.h"

#include <algorithm>
#include <utility>

#include "../config/Icons.h"
#include "ToneSource.h"

namespace cyborg {

namespace {

constexpr size_t maximumNotifications = 30;
constexpr int64_t pulseIntervalMs = 1000;
constexpr int64_t ringForMs = 180000;
constexpr uint16_t alertPulseMs = 250;
constexpr uint16_t notificationPulseMs = 80;

std::vector<Note> melodyFor(AlertKind kind) {
  switch (kind) {
    case AlertKind::Alarm:
      return {{880, 140}, {0, 60}, {1175, 140}, {0, 60}, {1480, 220}, {0, 420}};
    case AlertKind::Timer:
      return {{1568, 90}, {0, 60}, {1568, 90}, {0, 60}, {1568, 90}, {0, 500}};
    case AlertKind::Reminder:
      return {{1047, 160}, {0, 60}, {1319, 240}, {0, 1400}};
  }
  return {};
}

}  // namespace

NotificationService::NotificationService(EventBus& eventBus, Scheduler& deadlineScheduler, SettingsService& settingsService,
                                         TimeService& timeService, AudioService& audioService, Vibrator& motor)
    : events(eventBus), scheduler(deadlineScheduler), settings(settingsService), time(timeService), audio(audioService), vibrator(motor) {}

void NotificationService::begin() {
  scheduler.add([this](int64_t) { return nextPulseMs; }, [this](int64_t nowMs) { handleRingTick(nowMs); }, false);
}

void NotificationService::post(const char* icon, const std::string& title, const std::string& message, const std::string& appId) {
  notifications.push_front({++lastId, icon, title, message, time.nowUtc(), appId});
  if (notifications.size() > maximumNotifications) notifications.pop_back();
  if (alerts.empty()) {
    audio.playEffect(SoundEffect::Notification);
    if (!settings.get().silentMode) vibrator.pulse(notificationPulseMs);
  }
  events.post({EventType::NotificationsChanged, 1, lastId});
}

void NotificationService::remove(uint32_t id) {
  notifications.erase(std::remove_if(notifications.begin(), notifications.end(), [id](const Notification& item) { return item.id == id; }),
                      notifications.end());
  events.post({EventType::NotificationsChanged});
}

void NotificationService::clear() {
  notifications.clear();
  events.post({EventType::NotificationsChanged});
}

void NotificationService::raise(Alert alert) {
  alerts.push_back(std::move(alert));
  if (alerts.size() == 1) startRinging();
  events.post({EventType::AlertChanged});
}

void NotificationService::startRinging() {
  const int64_t now = time.nowUtcMs();
  ringUntilMs = now + ringForMs;
  nextPulseMs = now;
  scheduler.invalidate();
  audio.play(AudioChannel::Alert, std::make_shared<ToneSource>(melodyFor(alerts.front().kind), 0.8f, true));
}

void NotificationService::handleRingTick(int64_t nowUtcMs) {
  if (alerts.empty()) {
    nextPulseMs = noDeadline;
    return;
  }
  if (nowUtcMs >= ringUntilMs) {
    answer(AlertOutcome::Expired);
    return;
  }
  vibrator.pulse(alertPulseMs);
  nextPulseMs = nowUtcMs + pulseIntervalMs;
}

void NotificationService::answer(AlertOutcome outcome) {
  if (alerts.empty()) return;
  Alert answered = std::move(alerts.front());
  alerts.pop_front();
  audio.stop(AudioChannel::Alert);
  nextPulseMs = noDeadline;
  scheduler.invalidate();
  if (answered.whenAnswered) answered.whenAnswered(outcome);
  if (outcome == AlertOutcome::Expired) {
    post(answered.kind == AlertKind::Alarm ? icons::alarm : answered.kind == AlertKind::Timer ? icons::hourglass : icons::calendar,
         answered.title, "Missed: " + answered.message);
  }
  if (!alerts.empty()) startRinging();
  events.post({EventType::AlertChanged});
}

}  // namespace cyborg
