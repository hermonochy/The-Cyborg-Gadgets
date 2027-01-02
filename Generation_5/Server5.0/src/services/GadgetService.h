#pragma once

#include <cstdint>
#include <functional>

#include "../server/Desk.h"
#include "TrustedGadgets.h"

namespace cyborg {

// The list of trusted gadgets, for their owner.
class GadgetService : public Service {
 public:
  explicit GadgetService(TrustedGadgets& gadgets, Sessions& sessions);

  std::function<void(uint32_t seconds)> openPairing;
  std::function<void(const PeerAddress&)> forgotten;  // Its connection must end.
  std::function<void()> accessChanged;

  std::span<const Operation> operations() const override;

 private:
  void list(Call& call);
  void setAccess(Call& call);
  void forget(Call& call);
  void pair(Call& call);
  void getCode(Call& call);
  void setCode(Call& call);

  TrustedGadgets& gadgets;
  Sessions& sessions;
};

}  // namespace cyborg
