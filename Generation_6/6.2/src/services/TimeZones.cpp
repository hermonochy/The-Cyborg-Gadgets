#include "TimeZones.h"

#include <cctype>
#include <cstring>

namespace cyborg {

namespace {

class RuleReader {
 public:
  explicit RuleReader(const char* text) : cursor(text) {}

  void skipName() {
    if (*cursor == '<') {
      while (*cursor && *cursor != '>') ++cursor;
      if (*cursor) ++cursor;
    } else {
      while (std::isalpha(static_cast<unsigned char>(*cursor))) ++cursor;
    }
  }

  bool accept(char expected) {
    if (*cursor != expected) return false;
    ++cursor;
    return true;
  }

  bool atOffset() const { return *cursor == '-' || *cursor == '+' || std::isdigit(static_cast<unsigned char>(*cursor)); }

  int number() {
    int value = 0;
    while (std::isdigit(static_cast<unsigned char>(*cursor))) value = value * 10 + (*cursor++ - '0');
    return value;
  }

  // [+|-]hours[:minutes[:seconds]]; hours may exceed 24.
  int32_t duration() {
    const bool negative = accept('-');
    if (!negative) accept('+');
    int32_t seconds = number() * 3600;
    if (accept(':')) seconds += number() * 60;
    if (accept(':')) seconds += number();
    return negative ? -seconds : seconds;
  }

 private:
  const char* cursor;
};

}  // namespace

const ZoneInfo* findZone(const char* id) {
  for (size_t index = 0; index < timeZoneCount; ++index) {
    if (std::strcmp(timeZoneTable[index].id, id) == 0) return &timeZoneTable[index];
  }
  return nullptr;
}

TimeZone::TimeZone(const char* rule) {
  RuleReader reader(rule);
  reader.skipName();
  standardOffset = -reader.duration();  // POSIX counts west as positive.
  daylightOffset = standardOffset + 3600;
  reader.skipName();
  if (reader.atOffset()) daylightOffset = -reader.duration();

  const auto readTransition = [&reader](Transition& transition) {
    if (!reader.accept(',') || !reader.accept('M')) return false;
    transition.month = reader.number();
    reader.accept('.');
    transition.week = reader.number();
    reader.accept('.');
    transition.weekday = reader.number();
    if (reader.accept('/')) transition.secondOfDay = reader.duration();
    return true;
  };
  hasDaylight = readTransition(daylightStart) && readTransition(daylightEnd);
}

int64_t TimeZone::localSecondsOf(const Transition& transition, int year) {
  const int firstWeekday = weekdayOf(year, transition.month, 1);
  int day = 1 + (transition.weekday - firstWeekday + 7) % 7 + (transition.week - 1) * 7;
  while (day > daysInMonth(year, transition.month)) day -= 7;
  return daysFromCivil(year, transition.month, day) * secondsPerDay + transition.secondOfDay;
}

int32_t TimeZone::offsetAt(int64_t utcSeconds) const {
  if (!hasDaylight) return standardOffset;
  const int year = fromUnixSeconds(utcSeconds + standardOffset).year;
  const int64_t start = localSecondsOf(daylightStart, year) - standardOffset;
  const int64_t end = localSecondsOf(daylightEnd, year) - daylightOffset;
  const bool daylight = start < end ? utcSeconds >= start && utcSeconds < end : utcSeconds >= start || utcSeconds < end;
  return daylight ? daylightOffset : standardOffset;
}

int64_t TimeZone::toUtc(const CivilTime& local) const {
  const int64_t localSeconds = toUnixSeconds(local);
  if (!hasDaylight) return localSeconds - standardOffset;
  const int32_t larger = standardOffset > daylightOffset ? standardOffset : daylightOffset;
  const int32_t smaller = standardOffset > daylightOffset ? daylightOffset : standardOffset;
  const int64_t earlier = localSeconds - larger;
  if (offsetAt(earlier) == larger) return earlier;
  const int64_t later = localSeconds - smaller;
  return later;
}

}  // namespace cyborg
