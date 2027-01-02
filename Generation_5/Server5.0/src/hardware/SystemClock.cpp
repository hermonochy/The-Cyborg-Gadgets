#include "SystemClock.h"

#include <sys/time.h>

namespace cyborg::systemclock {

int64_t nowUs() {
  timeval now;
  gettimeofday(&now, nullptr);
  return now.tv_sec * 1'000'000LL + now.tv_usec;
}

void set(int64_t utcUs) {
  const timeval now{static_cast<time_t>(utcUs / 1'000'000), static_cast<suseconds_t>(utcUs % 1'000'000)};
  settimeofday(&now, nullptr);
}

}  // namespace cyborg::systemclock
