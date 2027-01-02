#include "JobRunner.h"

#include <exception>
#include <utility>

#include "Log.h"

namespace cyborg {

bool JobRunner::begin() {
  if (hasTask.exchange(true)) return true;
  if (!startTask(config, [this] { run(); })) hasTask = false;
  return hasTask;
}

void JobRunner::submit(Work work, Work whenDone) {
  ++outstanding;
  ++working;
  {
    LockGuard guard(mutex);
    jobs.push_back({std::move(work), std::move(whenDone)});
  }
  signal.give();
  begin();
}

void JobRunner::run() {
  for (;;) {
    signal.take();
    for (;;) {
      Job job;
      {
        LockGuard guard(mutex);
        if (jobs.empty()) break;
        job = std::move(jobs.front());
        jobs.pop_front();
      }
      try {
        job.work();
      } catch (const std::exception& error) {
        logError(config.name, "job failed: %s", error.what());
      }
      --working;
      // The closure is released on the interface task because it may own interface objects.
      loop.post([this, finished = std::move(job)] {
        --outstanding;
        if (finished.whenDone) finished.whenDone();
      });
    }
  }
}

}  // namespace cyborg
