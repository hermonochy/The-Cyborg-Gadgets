#pragma once

#include <functional>

#include "../server/Desk.h"
#include "SavedNetworks.h"
#include "WifiManager.h"

namespace cyborg {

// Lets gadgets see and change which networks the server uses. Passwords go in and never come out.
class WifiService : public Service {
 public:
  WifiService(Desk& desk, SavedNetworks& networks, WifiManager& manager, WifiRadio& radio);
  std::function<void()> disconnecting;

  std::span<const Operation> operations() const override;
  void announceChange();

 private:
  void status(Call& call);
  void list(Call& call);
  void save(Call& call);
  void remove(Call& call);
  void scan(Call& call);
  void connect(Call& call);
  void disconnect(Call& call);
  void describe(link::ByteWriter& out) const;

  Desk& desk;
  SavedNetworks& networks;
  WifiManager& manager;
  WifiRadio& radio;
};

}  // namespace cyborg
