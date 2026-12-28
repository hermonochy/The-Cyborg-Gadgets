#pragma once

#include <deque>
#include <functional>

#include "Rtos.h"

namespace cyborg {

// Runs on the interface task, the only task that may touch LVGL or service state.
// Other tasks hand work over with post().
class MainLoop {
 public:
  using Work = std::function<void()>;

  void post(Work work);
  void wake() { signal.give(); }
  void wakeFromInterrupt() { signal.giveFromInterrupt(); }

  // Runs everything posted so far, then sleeps until new work arrives or the timeout passes.
  void drain();
  void wait(uint32_t timeoutMs) { signal.take(timeoutMs); }

 private:
  Mutex mutex;
  Signal signal;
  std::deque<Work> pending;
};

}  // namespace cyborg
