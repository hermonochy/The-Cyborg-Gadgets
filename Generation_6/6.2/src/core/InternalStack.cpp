#include "InternalStack.h"

#include <cerrno>
#include <exception>
#include <utility>

#include "Log.h"
#include "Rtos.h"

namespace cyborg::internalstack {

namespace {

constexpr TaskConfig flashTask{"flash", 6144, 5, Core::System};

// Made once and lent out, as some callers come many thousand times in a row.
struct Outcome {
  Signal done;
  int errorNumber = 0;
  std::exception_ptr error;
};
constexpr size_t mostWaiting = 8;

struct Errand {
  void (*work)(void*);
  void* argument;
  Outcome* outcome;  // Null when nobody waits.
};

MessageQueue<Errand>& errands() {
  static MessageQueue<Errand> queue{mostWaiting};
  return queue;
}

MessageQueue<Outcome*>& freeOutcomes() {
  static MessageQueue<Outcome*> queue{mostWaiting};
  return queue;
}

void serve() {
  Errand errand;
  while (errands().receive(errand)) {
    errno = 0;
    std::exception_ptr error;
    try {
      errand.work(errand.argument);
    } catch (...) {
      error = std::current_exception();
    }
    if (!errand.outcome) continue;
    errand.outcome->errorNumber = errno;
    errand.outcome->error = std::move(error);
    errand.outcome->done.give();
  }
}

}  // namespace

void begin() {
  errands();
  static Outcome outcomes[mostWaiting];
  for (Outcome& outcome : outcomes) freeOutcomes().send(&outcome);
  if (!startTask(flashTask, serve)) logError("tasks", "nothing can use the internal storage");
}

void run(void (*work)(void*), void* argument) {
  Outcome* outcome;
  freeOutcomes().receive(outcome);
  errands().send({work, argument, outcome});
  outcome->done.take();
  const int errorNumber = outcome->errorNumber;
  const std::exception_ptr error = std::exchange(outcome->error, nullptr);
  freeOutcomes().send(outcome);
  if (error) std::rethrow_exception(error);
  errno = errorNumber;
}

void post(void (*work)(void*), void* argument) { errands().send({work, argument, nullptr}); }

}  // namespace cyborg::internalstack
