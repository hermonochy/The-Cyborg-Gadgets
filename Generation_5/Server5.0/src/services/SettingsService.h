#pragma once

#include "../server/Desk.h"
#include "Settings.h"

namespace cyborg {

// Lets an owner's gadget read and change the settings.
class SettingsService : public Service {
 public:
  explicit SettingsService(Settings& settings);
  std::span<const Operation> operations() const override;

 private:
  void list(Call& call);
  void get(Call& call);
  void set(Call& call);
  void reset(Call& call);

  Settings& settings;
};

}  // namespace cyborg
