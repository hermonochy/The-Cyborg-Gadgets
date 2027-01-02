#pragma once

#include <functional>

#include "../server/Desk.h"
#include "../storage/PathLocks.h"
#include "../storage/Volume.h"
#include "FirmwareUpdater.h"
#include "Settings.h"

namespace cyborg {

// Updates the server itself, over Bluetooth or from a file on its card.
class FirmwareService : public Service {
 public:
  FirmwareService(Desk& desk, Volume& volume, PathLocks& locks, const Settings& settings);

  std::function<bool()> isMaintenance;  // Somebody has held the button.
  std::function<void()> restartSoon;

  std::span<const Operation> operations() const override;
  bool isAtWork() const override;
  void abandonIfForgotten();

 private:
  bool isAllowed(Call& call);
  void info(Call& call);
  void begin(Call& call);
  void push(Call& call);
  void finish(Call& call);
  void abandon(Call& call);
  void install(Call& call);

  Desk& desk;
  Volume& volume;
  PathLocks& locks;
  const Settings& settings;
  FirmwareUpdater updater;
};

}  // namespace cyborg
