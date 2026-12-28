#pragma once

#include <cstdint>

namespace cyborg {

enum class WakeCause : uint8_t { PowerOn, BootButton, PowerButton, Touch, Motion, Timer, Unknown };

struct WakeSources {
  bool touch = false;   // Light sleep only: the touch interrupt pin cannot wake deep sleep.
  bool motion = false;
  uint64_t timerMs = 0;  // Zero for no timer.
};

// Both buttons always wake the watch; the options in WakeSources are extra.
namespace sleepcontrol {

// Returns after waking. Returns Unknown without sleeping when a button stays held down.
WakeCause lightSleep(const WakeSources& sources);

// Does not return on success; the watch restarts on wake. Returns false when a button stays held down.
bool deepSleep(const WakeSources& sources);

// Why the chip last started, and releasing of the pins that were held during deep sleep.
WakeCause startupCause();
void releaseHeldPins();

// Survives deep sleep but not a power cut.
struct RetainedState {
  uint32_t magic;
  int64_t nextWakeUtcMs;
  int64_t alarmsHandledUntilUtc;
  bool wakeOnMotion;
};
RetainedState& retained();
inline constexpr uint32_t retainedMagic = 0xC1B06605;

// The ESP32's sleep timer drifts by up to a few percent, so long waits are split: wake early,
// check the real-time clock, and sleep again for what is left.
uint64_t sleepSliceMs(int64_t remainingMs);

}  // namespace sleepcontrol
}  // namespace cyborg
