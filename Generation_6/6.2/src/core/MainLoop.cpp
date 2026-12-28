#include "MainLoop.h"

namespace cyborg {

void MainLoop::post(Work work) {
  {
    LockGuard guard(mutex);
    pending.push_back(std::move(work));
  }
  signal.give();
}

void MainLoop::drain() {
  size_t count;
  {
    LockGuard guard(mutex);
    count = pending.size();
  }
  // Bounded by the size at entry so work that reposts itself cannot starve the display.
  while (count-- > 0) {
    Work work;
    {
      LockGuard guard(mutex);
      if (pending.empty()) return;
      work = std::move(pending.front());
      pending.pop_front();
    }
    work();
  }
}

}  // namespace cyborg
