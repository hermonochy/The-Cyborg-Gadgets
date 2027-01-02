#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "../hardware/FlashStore.h"
#include "../hardware/WifiRadio.h"
#include "../link/Protocol.h"

namespace cyborg {

// Which hardware address a network gets to see. The rule alone decides, never a refusal: a network that turns the
// server away is left alone, not tried again under another address.
enum class AddressRule : uint8_t { Factory = 0, PerNetwork = 1, Daily = 2, EveryTime = 3, AsInSettings = 255 };

struct SavedNetwork {
  uint8_t place = 0;  // In the flash.
  std::string name, password;
  int8_t priority = 0;  // Higher first. Among equals the stronger signal decides.
  AddressRule addressRule = AddressRule::AsInSettings;
  bool isHidden = false;
};

class SavedNetworks {
 public:
  static constexpr int most = 8;

  void load();
  const std::vector<SavedNetwork>& all() const { return networks; }
  const SavedNetwork* find(std::string_view name) const;
  // Without a password, a known network keeps the one it has.
  link::Status save(SavedNetwork network, bool hasPassword);
  link::Status remove(std::string_view name);

  // day counts from 1970; 0 while the time is unknown.
  RadioAddress addressFor(const SavedNetwork& network, AddressRule usual, uint32_t day) const;
  static RadioAddress randomAddress();

 private:
  std::vector<SavedNetwork> networks;
  std::string secret;  // The addresses are made from it, so that nobody else can work them out.
  mutable FlashStore store{"networks"};
};

}  // namespace cyborg
