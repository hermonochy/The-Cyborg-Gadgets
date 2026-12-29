#pragma once

#include <string>

#include "../core/CivilTime.h"
#include "../core/EventBus.h"
#include "../core/Scheduler.h"
#include "../hardware/RealTimeClock.h"
#include "SettingsService.h"
#include "TimeZones.h"

namespace cyborg {

enum class TimeSyncState : uint8_t { Never, Running, Succeeded, Failed };

class TimeService {
 public:
  TimeService(MainLoop& mainLoop, EventBus& eventBus, Scheduler& deadlineScheduler, SettingsService& settingsService,
              RealTimeClock& hardwareClock);

  void begin();

  int64_t nowUtcMs() const;
  int64_t nowUtc() const { return nowUtcMs() / 1000; }
  CivilTime now() const { return zone.toLocal(nowUtc()); }
  CivilTime localAt(int64_t utcSeconds) const { return zone.toLocal(utcSeconds); }
  const TimeZone& localZone() const { return zone; }
  bool isTrusted() const { return trusted; }  // False until the clock has been set by the RTC, the user or NTP.

  void setLocal(const CivilTime& local);
  void readHardwareClock();  // After sleep, when the ESP32's own clock has drifted.

  void startNetworkSync();
  void stopNetworkSync();
  TimeSyncState syncState() const;
  int64_t lastSyncUtc() const { return lastSync; }

  std::string formatTime(const CivilTime& time, bool withSeconds = false) const;  // "21:05" or "9:05 PM"
  std::string formatDate(const CivilTime& date) const;                            // In the chosen order.
  static std::string formatLongDate(const CivilTime& date);                       // "Sunday 27 December"
  static const char* weekdayName(int weekday);
  static const char* monthName(int month);

 private:
  void setSystemClock(int64_t utcSeconds);
  void applyZone();
  void handleNetworkTime();

  MainLoop& loop;
  EventBus& events;
  Scheduler& scheduler;
  SettingsService& settings;
  RealTimeClock& hardware;
  EventBus::Subscription subscription;
  TimeZone zone;
  std::string zoneId;
  bool trusted = false;
  TimeSyncState state = TimeSyncState::Never;
  int64_t lastSync = 0;
  uint32_t syncStartedMs = 0;
};

}  // namespace cyborg
