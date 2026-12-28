#include "AlarmService.h"

#include <algorithm>

#include "../config/Icons.h"

namespace cyborg {

namespace {

constexpr const char* storeName = "alarms";
constexpr int64_t lateRingSeconds = 600;  // Later than this, an alarm is reported as missed instead.
constexpr uint8_t everyDay = 0x7F;
constexpr uint8_t workDays = 0x3E;
constexpr uint8_t weekend = 0x41;

}  // namespace

int64_t nextRingUtc(const Alarm& alarm, const TimeZone& zone, int64_t afterUtc) {
  const CivilTime today = zone.toLocal(afterUtc);
  const int64_t firstDay = daysFromCivil(today.year, today.month, today.day);
  for (int offset = 0; offset <= 8; ++offset) {
    CivilTime candidate = fromUnixSeconds((firstDay + offset) * secondsPerDay);
    if (alarm.weekdays != 0 && !(alarm.weekdays >> candidate.weekday & 1)) continue;
    candidate.hour = alarm.hour;
    candidate.minute = alarm.minute;
    const int64_t utc = zone.toUtc(candidate);
    if (utc > afterUtc) return utc;
  }
  return noDeadline;
}

std::string describeWeekdays(uint8_t weekdays) {
  if (weekdays == 0) return "Once";
  if (weekdays == everyDay) return "Every day";
  if (weekdays == workDays) return "Weekdays";
  if (weekdays == weekend) return "Weekends";
  std::string text;
  for (int step = 1; step <= 7; ++step) {  // Monday first.
    const int day = step % 7;
    if (!(weekdays >> day & 1)) continue;
    if (!text.empty()) text += " ";
    text += std::string(TimeService::weekdayName(day)).substr(0, 3);
  }
  return text;
}

AlarmService::AlarmService(EventBus& eventBus, Scheduler& deadlineScheduler, TimeService& timeService,
                           NotificationService& notificationService, JsonStore& jsonStore)
    : events(eventBus), scheduler(deadlineScheduler), time(timeService), notifications(notificationService), store(jsonStore) {}

void AlarmService::begin(int64_t handledUntil) {
  handledUntilUtc = handledUntil > 0 ? handledUntil : time.nowUtc();
  JsonDocument document(LargeJsonAllocator::instance());
  if (store.load(storeName, document)) {
    for (const JsonObjectConst item : document["alarms"].as<JsonArrayConst>()) {
      Alarm alarm;
      alarm.id = item["id"] | 0u;
      alarm.hour = item["hour"] | 7;
      alarm.minute = item["minute"] | 0;
      alarm.weekdays = item["weekdays"] | 0;
      alarm.enabled = item["enabled"] | false;
      alarm.label = item["label"] | "";
      alarm.snoozedUntilUtc = item["snoozedUntil"] | static_cast<int64_t>(0);
      if (alarm.id == 0 || alarm.hour > 23 || alarm.minute > 59) continue;
      lastId = std::max(lastId, alarm.id);
      alarms.push_back(std::move(alarm));
    }
  }
  scheduler.add([this](int64_t) {
    const int64_t next = nextRing();
    return next == noDeadline ? noDeadline : next * 1000;
  }, [this](int64_t nowMs) { ringDue(nowMs); }, true);
  subscription = events.subscribe([this](const Event& event) {
    // A clock set backwards must not make alarms wait for the old time to come round again.
    if (event.type == EventType::TimeChanged) {
      handledUntilUtc = std::min(handledUntilUtc, time.nowUtc());
      scheduler.invalidate();
    }
  });
}

int64_t AlarmService::dueUtc(const Alarm& alarm) const {
  if (!alarm.enabled) return noDeadline;
  if (alarm.snoozedUntilUtc > 0) return alarm.snoozedUntilUtc;
  return nextRingUtc(alarm, time.localZone(), handledUntilUtc);
}

int64_t AlarmService::nextRing() const {
  int64_t earliest = noDeadline;
  for (const Alarm& alarm : alarms) earliest = std::min(earliest, dueUtc(alarm));
  return earliest;
}

void AlarmService::ringDue(int64_t nowUtcMs) {
  const int64_t now = nowUtcMs / 1000;
  bool modified = false;
  for (Alarm& alarm : alarms) {
    const int64_t due = dueUtc(alarm);
    if (due > now) continue;
    if (now - due > lateRingSeconds) {
      CivilTime missed = time.localAt(due);
      notifications.post(icons::alarm, "Missed alarm", time.formatTime(missed) + (alarm.label.empty() ? "" : "  " + alarm.label), "time");
    } else {
      ring(alarm);
    }
    alarm.snoozedUntilUtc = 0;
    if (alarm.weekdays == 0) alarm.enabled = false;
    modified = true;
  }
  handledUntilUtc = now;
  if (modified) changed();
}

void AlarmService::ring(Alarm& alarm) {
  Alert alert;
  alert.kind = AlertKind::Alarm;
  alert.sourceId = alarm.id;
  alert.title = alarm.label.empty() ? "Alarm" : alarm.label;
  alert.message = time.formatTime(time.now());
  alert.canSnooze = true;
  alert.whenAnswered = [this, id = alarm.id](AlertOutcome outcome) {
    if (outcome == AlertOutcome::Snoozed) snooze(id);
  };
  notifications.raise(std::move(alert));
}

void AlarmService::snooze(uint32_t id) {
  for (Alarm& alarm : alarms) {
    if (alarm.id != id) continue;
    alarm.snoozedUntilUtc = time.nowUtc() + snoozeMinutes * 60;
    alarm.enabled = true;
    changed();
  }
}

uint32_t AlarmService::save(Alarm alarm) {
  alarm.snoozedUntilUtc = 0;
  const auto existing = std::find_if(alarms.begin(), alarms.end(), [&alarm](const Alarm& item) { return item.id == alarm.id; });
  if (alarm.id != 0 && existing != alarms.end()) {
    *existing = alarm;
  } else {
    if (alarms.size() >= maximumAlarms) return 0;
    alarm.id = ++lastId;
    alarms.push_back(alarm);
  }
  std::sort(alarms.begin(), alarms.end(), [](const Alarm& a, const Alarm& b) { return a.hour * 60 + a.minute < b.hour * 60 + b.minute; });
  changed();
  return alarm.id;
}

void AlarmService::remove(uint32_t id) {
  alarms.erase(std::remove_if(alarms.begin(), alarms.end(), [id](const Alarm& alarm) { return alarm.id == id; }), alarms.end());
  changed();
}

void AlarmService::setEnabled(uint32_t id, bool enabled) {
  for (Alarm& alarm : alarms) {
    if (alarm.id != id) continue;
    alarm.enabled = enabled;
    alarm.snoozedUntilUtc = 0;
    changed();
  }
}

void AlarmService::changed() {
  handledUntilUtc = std::max(handledUntilUtc, time.nowUtc());
  JsonDocument document(LargeJsonAllocator::instance());
  JsonArray items = document["alarms"].to<JsonArray>();
  for (const Alarm& alarm : alarms) {
    JsonObject item = items.add<JsonObject>();
    item["id"] = alarm.id;
    item["hour"] = alarm.hour;
    item["minute"] = alarm.minute;
    item["weekdays"] = alarm.weekdays;
    item["enabled"] = alarm.enabled;
    item["label"] = alarm.label;
    item["snoozedUntil"] = alarm.snoozedUntilUtc;
  }
  store.save(storeName, document);
  scheduler.invalidate();
  events.post({EventType::AlarmsChanged});
}

}  // namespace cyborg
