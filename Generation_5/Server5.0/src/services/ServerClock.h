#pragma once

#include <cstdint>
#include <functional>

#include "../link/Protocol.h"

namespace cyborg {

// Knows the time, how it came by it, and how far it may be off by now.
class ServerClock {
 public:
  std::function<void()> changed;

  int64_t nowUtcUs() const;
  uint32_t nowUtc() const;  // Seconds; 0 while the time is unknown.
  link::TimeState state() const;
  link::TimeSource source() const;
  int64_t syncedAtUs() const;
  uint32_t secondsSinceSync() const;  // link::never without one.
  uint32_t estimatedErrorMs() const;  // link::never while unknown.

  void set(int64_t utcUs, link::TimeSource source);
  // To be told after every sleep: the clock ran on an inaccurate oscillator for so long.
  void slept(uint64_t durationUs);

  void setErrorLimit(uint32_t seconds) { errorLimitMs = seconds * 1000; }

 private:
  uint32_t errorLimitMs = 60'000;
};

}  // namespace cyborg
