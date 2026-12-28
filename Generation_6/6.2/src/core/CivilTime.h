#pragma once

#include <cstdint>

namespace cyborg {

// A calendar date and time with no zone attached.
struct CivilTime {
  int year = 1970;
  int month = 1;    // 1-12
  int day = 1;      // 1-31
  int hour = 0;
  int minute = 0;
  int second = 0;
  int weekday = 4;  // 0 is Sunday. Filled in by the conversions below, ignored as input.
};

inline constexpr int64_t secondsPerDay = 86400;

int64_t daysFromCivil(int year, int month, int day);  // Days since 1970-01-01.
int weekdayOf(int year, int month, int day);          // 0 is Sunday.
int daysInMonth(int year, int month);
bool isLeapYear(int year);
int64_t toUnixSeconds(const CivilTime& time);
CivilTime fromUnixSeconds(int64_t seconds);

}  // namespace cyborg
