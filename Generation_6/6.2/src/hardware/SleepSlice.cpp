#include "SleepControl.h"

namespace cyborg::sleepcontrol {

namespace {

constexpr int64_t exactBelowMs = 20000;
constexpr int64_t longestSliceMs = 6LL * 3600 * 1000;
constexpr int64_t earlyWakeDivisor = 16;  // Wake one sixteenth early.

}  // namespace

uint64_t sleepSliceMs(int64_t remainingMs) {
  if (remainingMs <= 0) return 1;
  if (remainingMs <= exactBelowMs) return static_cast<uint64_t>(remainingMs);
  const int64_t slice = remainingMs - remainingMs / earlyWakeDivisor;
  return static_cast<uint64_t>(slice < longestSliceMs ? slice : longestSliceMs);
}

}  // namespace cyborg::sleepcontrol
