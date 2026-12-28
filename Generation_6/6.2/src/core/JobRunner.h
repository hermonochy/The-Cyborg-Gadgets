#pragma once

#include <atomic>
#include <deque>
#include <functional>

#include "MainLoop.h"
#include "Rtos.h"

namespace cyborg {

// A single background task with a work queue. Completion callbacks run on the interface task.
class JobRunner {
 public:
  using Work = std::function<void()>;

  JobRunner(MainLoop& mainLoop, const TaskConfig& taskConfig) : loop(mainLoop), config(taskConfig) {}

  bool begin();
  void submit(Work work, Work whenDone = nullptr);
  bool isBusy() const { return outstanding > 0; }     // Includes completion callbacks that have not run yet.
  bool isWorking() const { return working > 0; }      // Work still to be done on the background task.

 private:
  struct Job {
    Work work;
    Work whenDone;
  };

  void run();

  MainLoop& loop;
  TaskConfig config;
  Mutex mutex;
  Signal signal;
  std::deque<Job> jobs;
  std::atomic<int> outstanding{0};
  std::atomic<int> working{0};
};

}  // namespace cyborg
