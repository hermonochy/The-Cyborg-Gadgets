#pragma once

#include <functional>

#include "../server/Desk.h"
#include "ServerClock.h"

namespace cyborg {

// Gives gadgets the time, in UTC. Time zones are their own business.
class TimeService : public Service {
 public:
  TimeService(Desk& desk, ServerClock& clock);

  std::function<bool()> synchroniseNow;  // False if there is no way to.

  std::span<const Operation> operations() const override;
  void announceChange();

 private:
  void get(Call& call);
  void set(Call& call);
  void synchronise(Call& call);

  Desk& desk;
  ServerClock& clock;
};

}  // namespace cyborg
