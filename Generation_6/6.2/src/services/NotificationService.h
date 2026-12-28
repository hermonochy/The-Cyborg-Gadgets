#pragma once

#include <deque>
#include <string>

#include "../core/EventBus.h"
#include "../core/Scheduler.h"
#include "../hardware/Vibrator.h"
#include "AudioService.h"
#include "TimeService.h"

namespace cyborg {

struct Notification {
  uint32_t id = 0;
  const char* icon = nullptr;  // One of the constants in config/Icons.h.
  std::string title;
  std::string message;
  int64_t timeUtc = 0;
  std::string appId;  // Opened when the notification is tapped; may be empty.
};

enum class AlertKind : uint8_t { Alarm, Timer, Reminder };
enum class AlertOutcome : uint8_t { Dismissed, Snoozed, Expired };

// Something that rings until it is answered.
struct Alert {
  AlertKind kind = AlertKind::Alarm;
  uint32_t sourceId = 0;
  std::string title;
  std::string message;
  bool canSnooze = false;
  std::function<void(AlertOutcome)> whenAnswered;
};

class NotificationService {
 public:
  NotificationService(EventBus& eventBus, Scheduler& deadlineScheduler, SettingsService& settingsService, TimeService& timeService,
                      AudioService& audioService, Vibrator& motor);

  void begin();

  void post(const char* icon, const std::string& title, const std::string& message, const std::string& appId = "");
  void remove(uint32_t id);
  void clear();
  const std::deque<Notification>& all() const { return notifications; }  // Newest first.

  void raise(Alert alert);
  const Alert* currentAlert() const { return alerts.empty() ? nullptr : &alerts.front(); }
  void answer(AlertOutcome outcome);

 private:
  void startRinging();
  void handleRingTick(int64_t nowUtcMs);

  EventBus& events;
  Scheduler& scheduler;
  SettingsService& settings;
  TimeService& time;
  AudioService& audio;
  Vibrator& vibrator;
  std::deque<Notification> notifications;
  std::deque<Alert> alerts;
  uint32_t lastId = 0;
  int64_t nextPulseMs = noDeadline;
  int64_t ringUntilMs = noDeadline;
};

}  // namespace cyborg
