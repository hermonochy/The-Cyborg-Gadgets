#include "WifiService.h"

#include "../core/Retained.h"

namespace cyborg {

using link::Access;
using link::Status;

WifiService::WifiService(Desk& desk, SavedNetworks& networks, WifiManager& manager, WifiRadio& radio)
    : Service(link::ServiceId::Wifi, 1, "Wi-Fi", "profiles priorities random-address scan"), desk(desk), networks(networks), manager(manager), radio(radio) {}

std::span<const Operation> WifiService::operations() const {
  static constexpr Operation table[] = {
      {link::op::WifiStatus, "STATUS", Access::Gadget, calls<&WifiService::status>},
      {link::op::Networks, "NETWORKS", Access::Gadget, calls<&WifiService::list>},
      {link::op::SaveNetwork, "SAVE", Access::Owner, calls<&WifiService::save>},
      {link::op::RemoveNetwork, "REMOVE", Access::Owner, calls<&WifiService::remove>},
      {link::op::Scan, "SCAN", Access::Gadget, calls<&WifiService::scan>},
      {link::op::Connect, "CONNECT", Access::Gadget, calls<&WifiService::connect>},
      {link::op::Disconnect, "DISCONNECT", Access::Owner, calls<&WifiService::disconnect>},
  };
  return table;
}

void WifiService::describe(link::ByteWriter& out) const {
  const bool isOnline = manager.state() == WifiManager::State::Online || manager.state() == WifiManager::State::Hosting;
  out.u8(static_cast<uint8_t>(manager.state())).u8(static_cast<uint8_t>(manager.lastTrouble())).text(manager.networkName());
  out.text(isOnline ? radio.addressText() : "").i8(isOnline ? radio.signal() : 0);
}

void WifiService::announceChange() {
  desk.announce(link::ServiceId::Wifi, link::wifiChanged, [this](link::ByteWriter& out) { describe(out); });
}

void WifiService::status(Call& call) { describe(call.out); }

void WifiService::list(Call& call) {
  call.out.u8(static_cast<uint8_t>(networks.all().size()));
  for (const SavedNetwork& network : networks.all()) {
    const Retained& kept = retained();
    call.out.text(network.name)
        .u8(!network.password.empty())
        .i8(network.priority)
        .u8(static_cast<uint8_t>(network.addressRule))
        .u8(network.isHidden)
        .u8(kept.networkTrouble[network.place])
        .u8(kept.networkStrikes[network.place]);
  }
}

void WifiService::save(Call& call) {
  SavedNetwork network;
  network.name = call.in.text();
  const bool hasPassword = call.in.u8() != 0;
  network.password = call.in.text();
  network.priority = call.in.i8();
  network.addressRule = static_cast<AddressRule>(call.in.u8());
  network.isHidden = call.in.u8() != 0;
  if (!call.isComplete()) return;
  const Status status = networks.save(std::move(network), hasPassword);
  if (status != Status::Ok) call.fail(status, status == Status::TooLarge ? "No room for another network" : status == Status::InvalidRequest ? "A name has 1 to 32 characters, a password 8 to 64" : "");
}

void WifiService::remove(Call& call) {
  const std::string_view name = call.in.text();
  if (call.isComplete()) call.succeeds(networks.remove(name));
}

void WifiService::scan(Call& call) {
  if (manager.isBusy()) return call.fail(Status::Busy, "Wi-Fi is in use");
  const Ticket ticket = call.later();
  manager.scanFor([this, ticket](const std::vector<WifiNetwork>& visible) {
    desk.answer(ticket, Status::Ok, [&](link::ByteWriter& out) {
      out.u8(0);
      uint8_t count = 0;
      for (const WifiNetwork& network : visible) {
        if (out.remaining() < 40) break;
        out.text(network.name).i8(network.signal).u8(network.channel).u8(network.isOpen).u8(networks.find(network.name) != nullptr);
        ++count;
      }
      out.putU8(0, count);
    });
  });
}

void WifiService::connect(Call& call) {
  if (networks.all().empty()) return call.fail(Status::WifiUnavailable, "No saved network");
  if (manager.state() == WifiManager::State::Hosting) return call.fail(Status::Busy, "The server has a network of its own open");
  manager.start(true);
}

void WifiService::disconnect(Call& /*call*/) {
  if (disconnecting) disconnecting();
  manager.stop();
}

}  // namespace cyborg
