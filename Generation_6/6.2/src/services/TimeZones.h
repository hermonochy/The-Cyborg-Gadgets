#pragma once

#include <cstddef>
#include <cstdint>

#include "../core/CivilTime.h"

namespace cyborg {

struct ZoneInfo {
  const char* id;    // IANA name, used in saved settings.
  const char* city;  // Shown to the user.
  const char* rule;  // POSIX TZ string holding the current offset and daylight saving rule.
};

extern const ZoneInfo timeZoneTable[];
extern const size_t timeZoneCount;
extern const char* const timeZoneDatabaseVersion;

const ZoneInfo* findZone(const char* id);

// Evaluates a POSIX TZ rule without touching the process-wide TZ variable, so any number of zones can
// be shown at once. It knows the current rules only, not historical changes.
class TimeZone {
 public:
  explicit TimeZone(const char* rule = "UTC0");

  int32_t offsetAt(int64_t utcSeconds) const;
  // True when clocks are ahead of their winter setting. Compares offsets because Ireland's rule is written backwards.
  bool isSummerTimeAt(int64_t utcSeconds) const {
    return hasDaylight && offsetAt(utcSeconds) == (standardOffset > daylightOffset ? standardOffset : daylightOffset);
  }
  CivilTime toLocal(int64_t utcSeconds) const { return fromUnixSeconds(utcSeconds + offsetAt(utcSeconds)); }

  // A local time skipped by a spring change maps to the same distance after the change; a repeated
  // autumn time maps to its first occurrence.
  int64_t toUtc(const CivilTime& local) const;

 private:
  struct Transition {
    int month = 0;
    int week = 0;  // 5 means the last one in the month.
    int weekday = 0;
    int32_t secondOfDay = 7200;
  };

  static int64_t localSecondsOf(const Transition& transition, int year);

  int32_t standardOffset = 0;
  int32_t daylightOffset = 0;
  bool hasDaylight = false;
  Transition daylightStart;
  Transition daylightEnd;
};

}  // namespace cyborg
