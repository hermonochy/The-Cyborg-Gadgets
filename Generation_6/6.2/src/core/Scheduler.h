#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <limits>
#include <utility>
#include <vector>

namespace cyborg {

inline constexpr int64_t noDeadline = std::numeric_limits<int64_t>::max();

// Wall-clock deadlines for everything that must happen whichever application is open. PowerService uses the
// same deadlines to choose how long the watch may sleep.
class Scheduler {
 public:
  enum class Wakes : uint8_t {
    Nothing,        // Cosmetic, such as the minute tick: can be missed while asleep.
    LightSleep,     // Worth a moment awake, but not a restart.
    AnySleep,
  };
  using NextDeadline = std::function<int64_t(int64_t nowUtcMs)>;
  using Action = std::function<void(int64_t nowUtcMs)>;

  void add(NextDeadline nextDeadline, Action action, Wakes wakes);
  void add(NextDeadline nextDeadline, Action action, bool wakesDevice) { add(std::move(nextDeadline), std::move(action), wakesDevice ? Wakes::AnySleep : Wakes::Nothing); }

  // Call after anything that affects a deadline, including a clock change.
  void invalidate() { stale = true; }

  void run(int64_t nowUtcMs);
  int64_t nextDeadline(int64_t nowUtcMs);
  int64_t nextWake(int64_t nowUtcMs, bool isDeepSleep);

 private:
  struct Entry {
    NextDeadline nextDeadline;
    Action action;
    Wakes wakes;
    int64_t deadline = noDeadline;
  };

  void refresh(int64_t nowUtcMs);

  std::vector<Entry> entries;
  std::atomic<bool> stale{true};
};

}  // namespace cyborg
