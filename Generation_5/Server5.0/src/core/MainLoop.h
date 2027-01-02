#pragma once

#include <cstdint>
#include <functional>
#include <mutex>
#include <vector>

#include "Platform.h"

namespace cyborg {

// The one task on which all services run. Radio callbacks only leave work here, so nothing above them needs locks.
class MainLoop {
 public:
  using Task = std::function<void()>;

  void begin() { signal.begin(); }
  void post(Task task);  // From any task.
  void wake() { signal.raise(); }
  void wakeFromInterrupt() { signal.raiseFromInterrupt(); }

  int after(uint32_t delayMs, Task task);  // Once.
  void cancel(int& timer);                 // Harmless when it has already run.
  uint32_t msUntilTimer() const;           // UINT32_MAX without one.

  // Runs what is due. If that is nothing, waits for more.
  void runOnce(uint32_t longestWaitMs);

 private:
  struct Timer {
    int id;
    uint32_t dueMs;
    Task task;
  };

  bool runDue();

  std::mutex guard;
  std::vector<Task> posted;
  std::vector<Timer> timers;
  int lastTimer = 0;
  Signal signal;
};

}  // namespace cyborg
