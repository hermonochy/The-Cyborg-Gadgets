#include "CivilTime.h"

namespace cyborg {

// Both conversions count in 400-year eras of a year that starts in March, which puts the leap day last.
int64_t daysFromCivil(int year, int month, int day) {
  const int64_t shiftedYear = static_cast<int64_t>(year) - (month <= 2);
  const int64_t era = (shiftedYear >= 0 ? shiftedYear : shiftedYear - 399) / 400;
  const int64_t yearOfEra = shiftedYear - era * 400;
  const int64_t dayOfYear = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
  const int64_t dayOfEra = yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100 + dayOfYear;
  return era * 146097 + dayOfEra - 719468;
}

int weekdayOf(int year, int month, int day) {
  const int64_t days = daysFromCivil(year, month, day);
  return static_cast<int>(((days + 4) % 7 + 7) % 7);
}

bool isLeapYear(int year) { return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0; }

int daysInMonth(int year, int month) {
  static constexpr uint8_t lengths[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  return month == 2 && isLeapYear(year) ? 29 : lengths[month - 1];
}

int64_t toUnixSeconds(const CivilTime& time) {
  return daysFromCivil(time.year, time.month, time.day) * secondsPerDay + time.hour * 3600 + time.minute * 60 + time.second;
}

CivilTime fromUnixSeconds(int64_t seconds) {
  int64_t days = seconds / secondsPerDay;
  int64_t remainder = seconds % secondsPerDay;
  if (remainder < 0) {
    remainder += secondsPerDay;
    --days;
  }
  const int64_t shifted = days + 719468;
  const int64_t era = (shifted >= 0 ? shifted : shifted - 146096) / 146097;
  const int64_t dayOfEra = shifted - era * 146097;
  const int64_t yearOfEra = (dayOfEra - dayOfEra / 1460 + dayOfEra / 36524 - dayOfEra / 146096) / 365;
  const int64_t dayOfYear = dayOfEra - (365 * yearOfEra + yearOfEra / 4 - yearOfEra / 100);
  const int64_t shiftedMonth = (5 * dayOfYear + 2) / 153;

  CivilTime time;
  time.day = static_cast<int>(dayOfYear - (153 * shiftedMonth + 2) / 5 + 1);
  time.month = static_cast<int>(shiftedMonth < 10 ? shiftedMonth + 3 : shiftedMonth - 9);
  time.year = static_cast<int>(yearOfEra + era * 400 + (time.month <= 2));
  time.hour = static_cast<int>(remainder / 3600);
  time.minute = static_cast<int>(remainder % 3600 / 60);
  time.second = static_cast<int>(remainder % 60);
  time.weekday = static_cast<int>(((days + 4) % 7 + 7) % 7);
  return time;
}

}  // namespace cyborg
