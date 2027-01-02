#include "MainLoop.h"

#include <algorithm>
#include <utility>

namespace cyborg {

namespace {

bool isDue(uint32_t dueMs, uint32_t nowMs) { return static_cast<int32_t>(nowMs - dueMs) >= 0; }

}  // namespace

void MainLoop::post(Task task) {
  {
    const std::lock_guard<std::mutex> lock(guard);
    posted.push_back(std::move(task));
  }
  signal.raise();
}

int MainLoop::after(uint32_t delayMs, Task task) {
  timers.push_back({++lastTimer, uptimeMs() + delayMs, std::move(task)});
  return lastTimer;
}

void MainLoop::cancel(int& timer) {
  std::erase_if(timers, [timer](const Timer& item) { return item.id == timer; });
  timer = 0;
}

uint32_t MainLoop::msUntilTimer() const {
  uint32_t nearest = UINT32_MAX;
  const uint32_t now = uptimeMs();
  for (const Timer& timer : timers) nearest = std::min(nearest, isDue(timer.dueMs, now) ? 0 : timer.dueMs - now);
  return nearest;
}

bool MainLoop::runDue() {
  bool hasRun = false;
  std::vector<Task> tasks;
  {
    const std::lock_guard<std::mutex> lock(guard);
    tasks.swap(posted);
  }
  for (Task& task : tasks) {
    task();
    hasRun = true;
  }
  const uint32_t now = uptimeMs();
  while (true) {
    const auto due = std::find_if(timers.begin(), timers.end(), [now](const Timer& timer) { return isDue(timer.dueMs, now); });
    if (due == timers.end()) break;
    const Task task = std::move(due->task);
    timers.erase(due);  // First, because the task may set or cancel timers.
    task();
    hasRun = true;
  }
  return hasRun;
}

void MainLoop::runOnce(uint32_t longestWaitMs) {
  if (runDue()) return;
  const uint32_t wait = std::min(longestWaitMs, msUntilTimer());
  if (wait > 0) signal.wait(wait);
  runDue();
}

}  // namespace cyborg
