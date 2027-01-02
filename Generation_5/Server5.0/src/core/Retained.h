#pragma once

#include <cstdint>

namespace cyborg {

// What must survive deep sleep and restarts, but not a loss of power. Kept in the memory of the chip's real-time clock.
struct Retained {
  // The clock.
  int64_t syncedAtUs = 0;       // When the time was last set, in that time. 0 if never since power was connected.
  uint64_t sleptSinceSyncUs = 0;
  int32_t sleepRatePpm = 0;     // How much the clock must be sped up while asleep.
  uint8_t timeSource = 0;
  uint8_t rateIsKnown = 0;

  // Work that comes round again, as moments of the chip's clock.
  int64_t nextWifiUs = 0;
  int64_t nextListenUs = 0;
  int64_t nextTidyUs = 0;
  uint8_t wifiFailures = 0;
  // For each place in the list of saved networks: what went wrong last, how often, and when it is worth another try.
  static constexpr int networkCount = 8;
  uint8_t networkTrouble[networkCount] = {};
  uint8_t networkStrikes[networkCount] = {};
  int64_t networkHeldUntilUs[networkCount] = {};

  int64_t sleepStartedUs = 0;  // 0 while awake.
  uint8_t cardWasReady = 0;
  uint8_t buttonIsHighWhenTouched = 0;

  // Counted for diagnostics.
  uint32_t deepSleeps = 0;
  uint32_t lightSleeps = 0;
  uint64_t asleepUs = 0;
  uint32_t crashes = 0;
  int64_t quietSinceUs = 0;     // When a gadget or the button was last there.
};

// The one copy. Empty after the power was connected.
Retained& retained();
void forgetRetained();

}  // namespace cyborg
