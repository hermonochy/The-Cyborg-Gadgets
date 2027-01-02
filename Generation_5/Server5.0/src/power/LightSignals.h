#pragma once

#include <cstdint>

#include "../core/MainLoop.h"
#include "../hardware/StatusLight.h"

namespace cyborg {

// The server's only way to say something by itself.
class LightSignals {
 public:
  explicit LightSignals(MainLoop& loop) : loop(loop) {}
  void begin() { light.begin(); }
  void setUsed(bool isUsed);
  void flash(int times);      // Heard you: 1. Something is wrong: 3.
  void setWaiting(bool isOn);  // Slow flashes while the server is open for pairing and changes.
  void off();                  // Before sleeping.

 private:
  void step();

  MainLoop& loop;
  StatusLight light;
  int remaining = 0, timer = 0;
  bool isOn = false, isWaiting = false, isUsed = true;
};

}  // namespace cyborg
