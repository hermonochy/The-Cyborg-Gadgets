#include "TimeService.h"

#include <stdlib.h>
#include <sys/time.h>
#include <time.h>

#include <cstdio>

#include "../core/Log.h"
#include "../hardware/NetworkTime.h"

namespace cyborg {

namespace {

constexpr int64_t minuteMs = 60000;
constexpr int64_t firstPlausibleUtc = 1735689600;  // 2025-01-01
constexpr uint32_t syncTimeoutMs = 20000;

}  // namespace

TimeService::TimeService(MainLoop& mainLoop, EventBus& eventBus, Scheduler& deadlineScheduler, SettingsService& settingsService,
                         RealTimeClock& hardwareClock)
    : loop(mainLoop), events(eventBus), scheduler(deadlineScheduler), settings(settingsService), hardware(hardwareClock) {}

void TimeService::begin() {
  applyZone();
  readHardwareClock();
  scheduler.add([](int64_t nowMs) { return (nowMs / minuteMs + 1) * minuteMs; },
                [this](int64_t) { events.post({EventType::MinuteChanged}); }, false);
  subscription = events.subscribe([this](const Event& event) {
    if (event.type == EventType::SettingsChanged && settings.get().timeZone != zoneId) {
      applyZone();
      scheduler.invalidate();
      events.post({EventType::TimeChanged});
    }
  });
}

int64_t TimeService::nowUtcMs() const {
  timeval now = {};
  gettimeofday(&now, nullptr);
  return static_cast<int64_t>(now.tv_sec) * 1000 + now.tv_usec / 1000;
}

void TimeService::applyZone() {
  zoneId = settings.get().timeZone;
  const ZoneInfo* info = findZone(zoneId.c_str());
  const char* rule = info ? info->rule : "UTC0";
  zone = TimeZone(rule);
  // Only the C library's own conversions use this; FAT needs it for file dates.
  setenv("TZ", rule, 1);
  tzset();
}

void TimeService::setSystemClock(int64_t utcSeconds) {
  const timeval value = {static_cast<time_t>(utcSeconds), 0};
  settimeofday(&value, nullptr);
  trusted = true;
  scheduler.invalidate();
}

void TimeService::readHardwareClock() {
  int64_t utc = 0;
  if (hardware.read(utc) && utc >= firstPlausibleUtc) {
    setSystemClock(utc);
  } else if (!trusted) {
    logWarning("time", "the real-time clock is not set");
  }
}

void TimeService::setLocal(const CivilTime& local) {
  const int64_t utc = zone.toUtc(local);
  setSystemClock(utc);
  hardware.write(utc);
  events.post({EventType::TimeChanged});
}

void TimeService::startNetworkSync() {
  state = TimeSyncState::Running;
  syncStartedMs = uptimeMs();
  NetworkTime::start([this] { loop.post([this] { handleNetworkTime(); }); });
  events.post({EventType::TimeChanged});
}

void TimeService::stopNetworkSync() {
  NetworkTime::stop();
  if (state != TimeSyncState::Running) return;
  state = TimeSyncState::Failed;
  events.post({EventType::TimeChanged});
}

void TimeService::handleNetworkTime() {
  // SNTP has already set the system clock.
  state = TimeSyncState::Succeeded;
  lastSync = nowUtc();
  trusted = true;
  hardware.write(lastSync);
  scheduler.invalidate();
  events.post({EventType::TimeChanged});
}

TimeSyncState TimeService::syncState() const {
  const bool timedOut = state == TimeSyncState::Running && uptimeMs() - syncStartedMs > syncTimeoutMs;
  return timedOut ? TimeSyncState::Failed : state;
}

std::string TimeService::formatTime(const CivilTime& time, bool withSeconds) const {
  char text[20];
  int hour = time.hour;
  const char* suffix = "";
  if (!settings.get().use24Hour) {
    suffix = hour < 12 ? " AM" : " PM";
    hour = hour % 12 == 0 ? 12 : hour % 12;
  }
  const char* pattern = settings.get().use24Hour ? "%02d:%02d" : "%d:%02d";
  int length = snprintf(text, sizeof(text), pattern, hour, time.minute);
  if (withSeconds) length += snprintf(text + length, sizeof(text) - length, ":%02d", time.second);
  snprintf(text + length, sizeof(text) - length, "%s", suffix);
  return text;
}

std::string TimeService::formatDate(const CivilTime& date) const {
  char text[24];
  switch (settings.get().dateFormat) {
    case DateFormat::DayMonthYear:
      snprintf(text, sizeof(text), "%02d/%02d/%04d", date.day, date.month, date.year);
      break;
    case DateFormat::MonthDayYear:
      snprintf(text, sizeof(text), "%02d/%02d/%04d", date.month, date.day, date.year);
      break;
    case DateFormat::YearMonthDay:
      snprintf(text, sizeof(text), "%04d-%02d-%02d", date.year, date.month, date.day);
      break;
  }
  return text;
}

std::string TimeService::formatLongDate(const CivilTime& date) {
  return std::string(weekdayName(date.weekday)) + " " + std::to_string(date.day) + " " + monthName(date.month);
}

const char* TimeService::weekdayName(int weekday) {
  static constexpr const char* names[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
  return names[weekday % 7];
}

const char* TimeService::monthName(int month) {
  static constexpr const char* names[] = {"January", "February", "March",     "April",   "May",      "June",
                                          "July",    "August",   "September", "October", "November", "December"};
  return names[(month + 11) % 12];
}

}  // namespace cyborg
