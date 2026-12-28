#include "RealTimeClock.h"

#include <SensorPCF85063.hpp>
#include <Wire.h>

#include "../core/CivilTime.h"
#include "../core/Log.h"

namespace cyborg {

namespace {

constexpr int firstPlausibleYear = 2025;

}  // namespace

RealTimeClock::RealTimeClock(I2cBus& i2cBus) : bus(i2cBus) {}
RealTimeClock::~RealTimeClock() = default;

bool RealTimeClock::begin() {
  LockGuard guard(bus.mutex());
  auto candidate = std::make_unique<SensorPCF85063>();
  if (!candidate->begin(Wire)) {
    logError("rtc", "PCF85063 did not answer");
    return false;
  }
  chip = std::move(candidate);
  return true;
}

bool RealTimeClock::read(int64_t& utcSeconds) {
  if (!chip) return false;
  LockGuard guard(bus.mutex());
  if (!chip->isClockIntegrityGuaranteed()) return false;
  const RTC_DateTime now = chip->getDateTime();
  if (now.getYear() < firstPlausibleYear || now.getMonth() < 1 || now.getMonth() > 12 || now.getDay() < 1) return false;
  CivilTime time;
  time.year = now.getYear();
  time.month = now.getMonth();
  time.day = now.getDay();
  time.hour = now.getHour();
  time.minute = now.getMinute();
  time.second = now.getSecond();
  utcSeconds = toUnixSeconds(time);
  return true;
}

void RealTimeClock::write(int64_t utcSeconds) {
  if (!chip) return;
  const CivilTime time = fromUnixSeconds(utcSeconds);
  LockGuard guard(bus.mutex());
  chip->setDateTime(RTC_DateTime(time.year, time.month, time.day, time.hour, time.minute, time.second));
}

}  // namespace cyborg
