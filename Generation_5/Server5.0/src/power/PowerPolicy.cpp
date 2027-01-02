#include "PowerPolicy.h"

#include <algorithm>

namespace cyborg {

const char* textOf(PowerState state) {
  switch (state) {
    case PowerState::Startup: return "starting";
    case PowerState::Idle: return "idle";
    case PowerState::Discovery: return "looking around";
    case PowerState::Connected: return "connected";
    case PowerState::Processing: return "working";
    case PowerState::Transferring: return "transferring";
    case PowerState::Synchronising: return "online";
    case PowerState::LightSleep: return "light sleep";
    case PowerState::DeepSleep: return "deep sleep";
    case PowerState::Maintenance: return "maintenance";
    case PowerState::Updating: return "updating";
    case PowerState::Streaming: return "streaming";
  }
  return "";
}

PowerDecision decidePower(const PowerFacts& facts, const Config& config) {
  using Sleep = PowerDecision::Sleep;
  constexpr uint64_t shortestSleepMs = 100;

  // Anything here would be destroyed by sleeping.
  if (facts.isUpdating) return {PowerState::Updating};
  if (facts.isStreaming) return {PowerState::Streaming};
  if (facts.isTransferring) return {PowerState::Transferring};
  if (facts.isProcessing) return {PowerState::Processing};
  if (facts.connections > 0) return {PowerState::Connected};
  if (facts.isOnline) return {PowerState::Synchronising};
  if (facts.isMaintenance) return {PowerState::Maintenance};
  if (facts.isWifiBusy || facts.isListening) return {PowerState::Discovery};
  if (facts.isUsbConnected || facts.isOnTrial) return {PowerState::Idle};
  if (facts.quietMs < config.attentiveSeconds * 1000ULL || facts.isButtonPressed || config.napSeconds == 0) return {PowerState::Idle};
  if (facts.isWindowOpen || facts.dueInMs < shortestSleepMs) return {PowerState::Discovery};

  const bool isLongQuiet = config.deepAfterMinutes > 0 && facts.quietMs >= config.deepAfterMinutes * 60'000ULL;
  const uint64_t wanted = isLongQuiet ? config.deepSleepSeconds * 1000ULL : config.napSeconds * 1000ULL;
  const uint64_t duration = std::min(wanted, facts.dueInMs);
  // Waking from deep sleep is a start from the beginning. That takes longer, and it heals.
  if (isLongQuiet || facts.isMemoryLow) return {PowerState::DeepSleep, Sleep::Deep, duration};
  return {PowerState::LightSleep, Sleep::Light, duration};
}

}  // namespace cyborg
