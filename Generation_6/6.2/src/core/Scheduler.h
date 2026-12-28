#pragma once

#include <cstdint>
#include <functional>
#include <limits>
#include <vector>

namespace cyborg {

inline constexpr int64_t noDeadline = std::numeric_limits<int64_t>::max();

// Wall-clock deadlines for everything that must happen whichever application is open. PowerService uses the
// same deadlines to choose how long the watch may sleep.
class Scheduler {
 public:
  using NextDeadline = std::function<int64_t(int64_t nowUtcMs)>;
  using Action = std::function<void(int64_t nowUtcMs)>;

  // wakesDevice is false for cosmetic deadlines, such as the minute tick, that can be missed while asleep.
  void add(NextDeadline nextDeadline, Action action, bool wakesDevice);

  // Call after anything that affects a deadline, including a clock change.
  void invalidate() { stale = true; }

  void run(int64_t nowUtcMs);
  int64_t nextDeadline(int64_t nowUtcMs);
  int64_t nextWake(int64_t nowUtcMs);

 private:
  struct Entry {
    NextDeadline nextDeadline;
    Action action;
    bool wakesDevice;
    int64_t deadline = noDeadline;
  };

  void refresh(int64_t nowUtcMs);

  std::vector<Entry> entries;
  bool stale = true;
};

}  // namespace cyborg
