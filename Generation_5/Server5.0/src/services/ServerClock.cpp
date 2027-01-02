#include "ServerClock.h"

#include <algorithm>
#include <cstdlib>

#include "../core/Log.h"
#include "../core/Retained.h"
#include "../hardware/SystemClock.h"

namespace cyborg {

namespace {

constexpr int64_t million = 1'000'000;
constexpr int64_t awakePpm = 40;              // A crystal with some warming.
constexpr int64_t asleepPpm = 20'000;         // The oscillator as Espressif calibrates it, assumed with caution.
constexpr int64_t asleepLearnedPpm = 1'500;   // After its error has been measured against network time.
constexpr int64_t setErrorMs = 100;           // Of a time from the network or from a gadget.
constexpr uint64_t enoughSleepToLearnUs = 20 * 60 * million;
constexpr int32_t largestRatePpm = 100'000;

}  // namespace

int64_t ServerClock::nowUtcUs() const { return systemclock::nowUs(); }

uint32_t ServerClock::nowUtc() const { return retained().syncedAtUs == 0 ? 0 : static_cast<uint32_t>(nowUtcUs() / million); }

link::TimeSource ServerClock::source() const { return static_cast<link::TimeSource>(retained().timeSource); }

int64_t ServerClock::syncedAtUs() const { return retained().syncedAtUs; }

uint32_t ServerClock::secondsSinceSync() const {
  const int64_t since = retained().syncedAtUs;
  return since == 0 ? link::never : static_cast<uint32_t>(std::max<int64_t>(nowUtcUs() - since, 0) / million);
}

uint32_t ServerClock::estimatedErrorMs() const {
  const Retained& kept = retained();
  if (kept.syncedAtUs == 0) return link::never;
  const int64_t elapsed = std::max<int64_t>(nowUtcUs() - kept.syncedAtUs, 0);
  const int64_t asleep = std::min<int64_t>(static_cast<int64_t>(kept.sleptSinceSyncUs), elapsed);
  const int64_t errorUs = (elapsed - asleep) / million * awakePpm + asleep / million * (kept.rateIsKnown ? asleepLearnedPpm : asleepPpm);
  return static_cast<uint32_t>(std::min<int64_t>(setErrorMs + errorUs / 1000, link::never - 1));
}

link::TimeState ServerClock::state() const {
  if (retained().syncedAtUs == 0) return link::TimeState::Unknown;
  return estimatedErrorMs() > errorLimitMs ? link::TimeState::Uncertain : link::TimeState::Valid;
}

void ServerClock::set(int64_t utcUs, link::TimeSource source) {
  Retained& kept = retained();
  const int64_t before = nowUtcUs();
  if (kept.syncedAtUs != 0) {
    const int64_t error = utcUs - before;  // Positive if the clock was slow.
    // Almost all of it comes from sleeping, so it tells how the oscillator really runs. Moments of work are kept in
    // the same clock and move along with it.
    if (source == link::TimeSource::Network && kept.timeSource == static_cast<uint8_t>(source) && kept.sleptSinceSyncUs > enoughSleepToLearnUs) {
      const int64_t correction = error * million / static_cast<int64_t>(kept.sleptSinceSyncUs);
      if (std::llabs(correction) < largestRatePpm) {
        kept.sleepRatePpm = static_cast<int32_t>(std::clamp<int64_t>(kept.sleepRatePpm + correction, -largestRatePpm, largestRatePpm));
        kept.rateIsKnown = 1;
      }
    }
    logInfo("time", "set by the %s; it was off by %ld ms", source == link::TimeSource::Network ? "network" : "gadget",
            static_cast<long>(std::clamp<int64_t>(-error / 1000, -INT32_MAX, INT32_MAX)));
  } else {
    logInfo("time", "known now, from the %s", source == link::TimeSource::Network ? "network" : "gadget");
  }
  const int64_t shift = utcUs - before;
  for (int64_t* moment : {&kept.nextWifiUs, &kept.nextListenUs, &kept.nextTidyUs, &kept.quietSinceUs}) {
    if (*moment != 0) *moment += shift;
  }
  for (int64_t& moment : kept.networkHeldUntilUs) {
    if (moment != 0) moment += shift;
  }
  systemclock::set(utcUs);
  kept.syncedAtUs = utcUs;
  kept.sleptSinceSyncUs = 0;
  kept.timeSource = static_cast<uint8_t>(source);
  if (changed) changed();
}

void ServerClock::slept(uint64_t durationUs) {
  Retained& kept = retained();
  kept.sleptSinceSyncUs += durationUs;
  kept.asleepUs += durationUs;
  if (kept.sleepRatePpm != 0) systemclock::set(systemclock::nowUs() + static_cast<int64_t>(durationUs) / 1000 * kept.sleepRatePpm / 1000);
}

}  // namespace cyborg
