#pragma once

#include <string>
#include <vector>

#include "../core/EventBus.h"
#include "../core/Scheduler.h"
#include "JsonStore.h"
#include "NotificationService.h"
#include "TimeService.h"

namespace cyborg {

struct Alarm {
  uint32_t id = 0;
  uint8_t hour = 7;
  uint8_t minute = 0;
  uint8_t weekdays = 0;  // Bit 0 is Sunday. Zero rings once and then switches itself off.
  bool enabled = true;
  std::string label;
  int64_t snoozedUntilUtc = 0;
};

inline constexpr size_t maximumAlarms = 20;
inline constexpr int snoozeMinutes = 9;

// The first moment strictly after afterUtc at which the alarm should ring, ignoring snoozing.
int64_t nextRingUtc(const Alarm& alarm, const TimeZone& zone, int64_t afterUtc);
std::string describeWeekdays(uint8_t weekdays);

class AlarmService {
 public:
  AlarmService(EventBus& eventBus, Scheduler& deadlineScheduler, TimeService& timeService, NotificationService& notificationService,
               JsonStore& jsonStore);

  void begin(int64_t handledUntilUtc);  // Alarms due after this moment still ring; used after deep sleep.

  const std::vector<Alarm>& all() const { return alarms; }
  uint32_t save(Alarm alarm);  // Adds when id is zero. Returns the id, or zero when the list is full.
  void remove(uint32_t id);
  void setEnabled(uint32_t id, bool enabled);
  int64_t nextRing() const;  // UTC seconds, or noDeadline.
  int64_t handledUntil() const { return handledUntilUtc; }

 private:
  int64_t dueUtc(const Alarm& alarm) const;
  void ringDue(int64_t nowUtcMs);
  void ring(Alarm& alarm);
  void snooze(uint32_t id);
  void changed();

  EventBus& events;
  Scheduler& scheduler;
  TimeService& time;
  NotificationService& notifications;
  JsonStore& store;
  EventBus::Subscription subscription;
  std::vector<Alarm> alarms;
  uint32_t lastId = 0;
  int64_t handledUntilUtc = 0;
};

}  // namespace cyborg
