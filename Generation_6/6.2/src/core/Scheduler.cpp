#include "Scheduler.h"

#include <algorithm>
#include <utility>

namespace cyborg {

void Scheduler::add(NextDeadline nextDeadline, Action action, Wakes wakes) {
  entries.push_back({std::move(nextDeadline), std::move(action), wakes});
  stale = true;
}

void Scheduler::refresh(int64_t nowUtcMs) {
  if (!stale) return;
  stale = false;
  for (Entry& entry : entries) entry.deadline = entry.nextDeadline(nowUtcMs);
}

void Scheduler::run(int64_t nowUtcMs) {
  refresh(nowUtcMs);
  for (Entry& entry : entries) {
    if (entry.deadline > nowUtcMs) continue;
    entry.action(nowUtcMs);
    entry.deadline = entry.nextDeadline(nowUtcMs);
  }
}

int64_t Scheduler::nextDeadline(int64_t nowUtcMs) {
  refresh(nowUtcMs);
  int64_t earliest = noDeadline;
  for (const Entry& entry : entries) earliest = std::min(earliest, entry.deadline);
  return earliest;
}

int64_t Scheduler::nextWake(int64_t nowUtcMs, bool isDeepSleep) {
  refresh(nowUtcMs);
  int64_t earliest = noDeadline;
  for (const Entry& entry : entries) {
    if (entry.wakes == Wakes::AnySleep || (entry.wakes == Wakes::LightSleep && !isDeepSleep)) earliest = std::min(earliest, entry.deadline);
  }
  return earliest;
}

}  // namespace cyborg
