#include "SystemService.h"

#include <algorithm>

#include "../config/Version.h"
#include "../core/Log.h"
#include "../core/Retained.h"
#include "../hardware/SystemFacts.h"

namespace cyborg {

using link::Access;
using link::Status;

SystemService::SystemService(Sources sources) : Service(link::ServiceId::System, 1, "System", "versions events log nearby"), from(sources) {}

std::span<const Operation> SystemService::operations() const {
  static constexpr Operation table[] = {
      {link::op::Hello, "HELLO", Access::Visitor, calls<&SystemService::hello>},
      {link::op::Services, "SERVICES", Access::Visitor, calls<&SystemService::services>},
      {link::op::Describe, "DESCRIBE", Access::Visitor, calls<&SystemService::describe>},
      {link::op::Info, "INFO", Access::Gadget, calls<&SystemService::info>},
      {link::op::Echo, "ECHO", Access::Gadget, calls<&SystemService::echo>},
      {link::op::Listen, "LISTEN", Access::Gadget, calls<&SystemService::listen>},
      {link::op::Discover, "DISCOVER", Access::Gadget, calls<&SystemService::startDiscovery>},
      {link::op::Nearby, "NEARBY", Access::Gadget, calls<&SystemService::nearby>},
      {link::op::Restart, "RESTART", Access::Owner, calls<&SystemService::restart>},
      {link::op::Log, "LOG", Access::Owner, calls<&SystemService::log>},
  };
  return table;
}

uint8_t SystemService::flags() const {
  return static_cast<uint8_t>((from.gadgets.mayPair() ? 1 : 0) | (from.clock.state() == link::TimeState::Valid ? 2 : 0) | (from.volume.isReady() || retained().cardWasReady ? 4 : 0) |
                              (from.gadgets.count() == 0 ? 8 : 0) | (isMaintenance ? 16 : 0));
}

void SystemService::hello(Call& call) {
  const uint8_t oldest = call.in.u8(), newest = call.in.u8();
  const std::string_view name = call.in.text(), kind = call.in.text();
  if (!call.isComplete()) return;
  if (oldest > link::protocolVersion || newest < link::oldestProtocolVersion) return call.fail(Status::UnsupportedVersion);
  call.session.gadgetName = name;
  call.session.gadgetKind = kind;
  if (call.session.access > Access::Visitor) from.gadgets.noteVisit(call.session.peer, call.session.gadgetName, call.session.gadgetKind, from.clock.nowUtc());
  call.out.u8(std::min(newest, link::protocolVersion))
      .u16(link::longestPayload)
      .u8(link::requestsInFlight)
      .u8(static_cast<uint8_t>(call.session.access))
      .u64(from.settings.serverId())
      .text(from.settings.get().serverName)
      .u8(static_cast<uint8_t>(from.clock.state()))
      .u8(flags());
}

void SystemService::services(Call& call) {
  const std::vector<Service*>& all = from.desk.all();
  call.out.u8(static_cast<uint8_t>(all.size()));
  for (const Service* service : all) call.out.u8(service->id).u8(service->version).u8(static_cast<uint8_t>(service->operations().size())).text(service->name);
}

void SystemService::describe(Call& call) {
  const Service* service = from.desk.find(call.in.u8());
  if (!call.isComplete()) return;
  if (!service) return call.fail(Status::UnknownService);
  call.out.u8(service->id).u8(service->version).text(service->name).text(service->capabilities).u8(static_cast<uint8_t>(service->operations().size()));
  for (const Operation& operation : service->operations()) call.out.u8(operation.id).u8(static_cast<uint8_t>(operation.access)).text(operation.name);
}

void SystemService::info(Call& call) {
  const Retained& kept = retained();
  uint64_t total = 0, free = 0;
  from.volume.space(total, free);
  call.out.text(from.settings.get().serverName).text(firmwareVersion).u8(link::protocolVersion).u64(from.settings.serverId());
  call.out.u32(uptimeMs() / 1000).u8(static_cast<uint8_t>(startReason)).u32(kept.crashes);
  call.out.u32(systemfacts::freeMemory()).u32(systemfacts::lowestFreeMemory()).u32(systemfacts::largestFreeBlock());
  call.out.u8(static_cast<uint8_t>(from.volume.state())).u64(total).u64(free);
  call.out.u8(static_cast<uint8_t>(from.wifi.state())).u8(static_cast<uint8_t>(from.wifi.lastTrouble())).text(from.wifi.networkName());
  call.out.u8(static_cast<uint8_t>(from.sessions.count())).u8(static_cast<uint8_t>(powerState));
  call.out.u8(static_cast<uint8_t>(from.clock.state())).i64(from.clock.syncedAtUs() / 1'000'000).u16(systemfacts::batteryMillivolts());
  call.out.u32(kept.lightSleeps).u32(kept.deepSleeps).u32(static_cast<uint32_t>(kept.asleepUs / 1'000'000));
  call.out.text(log::lastError());
}

void SystemService::echo(Call& call) { call.out.bytes(call.in.position(), call.in.remaining()); }

void SystemService::listen(Call& call) {
  const uint8_t count = call.in.u8();
  const uint8_t* ids = call.in.take(count);
  if (call.isComplete()) call.session.listensTo.assign(ids, ids + count);
}

void SystemService::startDiscovery(Call& /*call*/) {
  if (discover) discover();
}

void SystemService::nearby(Call& call) {
  call.out.u8(0);
  uint8_t count = 0;
  for (const Sighting& sighting : sightings) {
    if (call.out.remaining() < 48) break;
    const NearbyGadget& gadget = sighting.gadget;
    call.out.bytes(gadget.address.bytes.data(), 6).u8(gadget.address.type).text(gadget.name).i8(gadget.signal).u8(gadget.isSeekingServer).u32((uptimeMs() - sighting.seenAtMs) / 1000);
    ++count;
  }
  call.out.putU8(0, count);
}

void SystemService::restart(Call& /*call*/) {
  if (restartSoon) restartSoon();
}

void SystemService::log(Call& call) {
  const uint32_t start = call.in.remaining() >= 4 ? call.in.u32() : 0;
  const std::string text = log::recentLines();
  if (start < text.size()) call.out.bytes(text.data() + start, std::min<size_t>(text.size() - start, call.out.remaining()));
}

void SystemService::announcePower() {
  from.desk.announce(link::ServiceId::System, link::powerChanged, [this](link::ByteWriter& out) { out.u8(static_cast<uint8_t>(powerState)); });
}

}  // namespace cyborg
