#pragma once

#include <cstdint>

namespace cyborg {

// Makes presses out of the level of the button. Each touch gives one event at most, however long it lasts.
class ButtonReader {
 public:
  enum class Press : uint8_t { None, Short, Long };

  static constexpr uint32_t debounceMs = 40, longMs = 2'000, stuckMs = 20'000;

  Press update(bool isPressed, uint32_t nowMs);
  void ignoreUntilReleased(uint32_t nowMs);  // For a button that was down already when the server started.
  bool isPressed() const { return isDown; }
  bool isStuck(uint32_t nowMs) const { return isDown && nowMs - changedAtMs >= stuckMs; }  // Something in the bag lies on it.
  bool needsAttention() const { return isDown || isLevelPressed != isDown; }               // Until then it has to be asked often.

 private:
  bool isLevelPressed = false, isDown = false, isUsedUp = false;
  uint32_t levelSinceMs = 0, changedAtMs = 0;
};

}  // namespace cyborg
