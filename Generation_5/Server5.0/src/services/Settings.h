#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

#include "../hardware/FlashStore.h"
#include "../link/Protocol.h"

namespace cyborg {

// Everything that can be changed without a new firmware. The defaults stand here; docs/POWER.md explains their cost.
struct Config {
  std::string serverName = "Server 5.0";

  bool wifiIsOn = true;
  uint32_t wifiScanMinutes = 60;     // 0: only when something needs a network.
  uint32_t wifiRetryMinutes = 15;    // After a failure; doubled each time, up to a day.
  uint32_t wifiAttempts = 2;         // For each network in one go.
  uint32_t wifiAddressRule = 2;      // See AddressRule.

  bool streamingIsOn = true;
  uint32_t streamIdleSeconds = 120;  // Then a stream that nobody fetches is closed.

  std::string timeServer1 = "pool.ntp.org", timeServer2 = "time.cloudflare.com", timeServer3 = "";
  uint32_t timeSyncHours = 12;
  uint32_t timeLimitSeconds = 60;    // An estimated error beyond this makes the time uncertain.

  uint32_t advertiseMs = 100;        // Between calls while attentive.
  uint32_t windowMs = 350;           // How long the server calls between two naps.
  uint32_t listenMinutes = 30;       // Between looking for gadgets that call; 0 never.
  uint32_t listenSeconds = 3;
  uint32_t linkIdleSeconds = 60;     // Then an unused connection is ended.

  uint32_t attentiveSeconds = 60;    // After a gadget or the button was there.
  uint32_t napSeconds = 5;           // Light sleep between two windows.
  uint32_t deepAfterMinutes = 15;    // Of quiet; 0 never.
  uint32_t deepSleepSeconds = 20;
  bool lightIsUsed = true;
  bool logIsDetailed = false;

  bool updatesAllowed = true;
  bool updatesNeedButton = true;     // A long touch at the server first.
};

class Settings {
 public:
  enum class Type : uint8_t { Number = 0, Switch = 1, Text = 2 };
  struct Item {
    const char* key;
    Type type;
    std::string value;
    uint32_t lowest, highest;  // For a text, its length.
  };

  void load();
  const Config& get() const { return config; }
  uint64_t serverId() const { return id; }

  static int count();
  Item item(int index) const;
  int find(std::string_view key) const;  // -1 if there is none.
  link::Status set(std::string_view key, std::string_view value);
  void reset();

  std::function<void()> changed;

 private:
  Config config;
  uint64_t id = 0;
  mutable FlashStore store{"settings"};
};

}  // namespace cyborg
