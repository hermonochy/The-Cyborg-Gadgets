#pragma once

#include <cstdint>
#include <functional>
#include <vector>

#include "../hardware/SleepControl.h"
#include "../power/PowerPolicy.h"
#include "../server/Desk.h"
#include "../storage/Volume.h"
#include "ServerClock.h"
#include "Settings.h"
#include "TrustedGadgets.h"
#include "WifiManager.h"

namespace cyborg {

// Says who the server is, what it offers and how it is doing.
class SystemService : public Service {
 public:
  struct Sources {
    Desk& desk;
    Sessions& sessions;
    const Settings& settings;
    const ServerClock& clock;
    Volume& volume;
    const WifiManager& wifi;
    TrustedGadgets& gadgets;
  };
  struct Sighting {
    NearbyGadget gadget;
    uint32_t seenAtMs;
  };

  explicit SystemService(Sources sources);

  PowerState powerState = PowerState::Startup;
  WakeReason startReason = WakeReason::PowerOn;
  bool isMaintenance = false;
  std::vector<Sighting> sightings;
  std::function<void()> discover;
  std::function<void()> restartSoon;

  std::span<const Operation> operations() const override;
  uint8_t flags() const;  // As in the advertisement.
  void announcePower();

 private:
  void hello(Call& call);
  void services(Call& call);
  void describe(Call& call);
  void info(Call& call);
  void echo(Call& call);
  void listen(Call& call);
  void startDiscovery(Call& call);
  void nearby(Call& call);
  void restart(Call& call);
  void log(Call& call);

  Sources from;
};

}  // namespace cyborg
