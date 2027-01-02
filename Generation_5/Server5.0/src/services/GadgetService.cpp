#include "GadgetService.h"

#include <algorithm>

namespace cyborg {

using link::Access;
using link::Status;

GadgetService::GadgetService(TrustedGadgets& gadgets, Sessions& sessions)
    : Service(link::ServiceId::Gadgets, 1, "Gadgets", "access-levels pairing-window"), gadgets(gadgets), sessions(sessions) {}

std::span<const Operation> GadgetService::operations() const {
  static constexpr Operation table[] = {
      {link::op::ListGadgets, "LIST", Access::Gadget, calls<&GadgetService::list>},
      {link::op::SetAccess, "ACCESS", Access::Owner, calls<&GadgetService::setAccess>},
      {link::op::Forget, "FORGET", Access::Owner, calls<&GadgetService::forget>},
      {link::op::OpenPairing, "PAIR", Access::Owner, calls<&GadgetService::pair>},
      {link::op::GetCode, "CODE", Access::Owner, calls<&GadgetService::getCode>},
      {link::op::SetCode, "SETCODE", Access::Owner, calls<&GadgetService::setCode>},
  };
  return table;
}

void GadgetService::list(Call& call) {
  const std::vector<TrustedGadget> all = gadgets.all();
  call.out.u8(static_cast<uint8_t>(all.size()));
  for (const TrustedGadget& gadget : all) {
    const auto& open = sessions.all();
    const bool isHere = std::any_of(open.begin(), open.end(), [&](const Session& session) { return session.isOpen() && session.peer == gadget.peer; });
    call.out.u8(gadget.id).text(gadget.name).text(gadget.kind).u8(static_cast<uint8_t>(gadget.access)).u32(gadget.lastSeenUtc).u8(isHere).u8(gadget.peer == call.session.peer);
  }
}

void GadgetService::setAccess(Call& call) {
  const uint8_t id = call.in.u8();
  const auto access = static_cast<Access>(call.in.u8());
  if (call.isComplete() && call.succeeds(gadgets.setAccess(id, access)) && accessChanged) accessChanged();
}

void GadgetService::forget(Call& call) {
  const uint8_t id = call.in.u8();
  PeerAddress peer;
  if (call.isComplete() && call.succeeds(gadgets.forget(id, &peer)) && forgotten) forgotten(peer);
}

void GadgetService::pair(Call& call) {
  const uint16_t seconds = call.in.u16();
  if (!call.isComplete()) return;
  if (seconds == 0 || seconds > 600) return call.fail(Status::InvalidRequest, "1 to 600 seconds");
  if (openPairing) openPairing(seconds);
  call.out.u32(gadgets.code());
}

void GadgetService::getCode(Call& call) { call.out.u32(gadgets.code()); }

void GadgetService::setCode(Call& call) {
  const uint32_t code = call.in.u32();
  if (call.isComplete() && !gadgets.setCode(code)) call.fail(Status::InvalidRequest, "A code has six digits and does not begin with 0");
}

}  // namespace cyborg
