#pragma once

#include <cstdint>

namespace cyborg {

enum class ButtonId : uint8_t { Boot, Power };
enum class ButtonGesture : uint8_t { None, ShortPress, DoublePress, LongPress };

// Turns raw level samples into gestures. Sample it at a steady rate while a button is active.
class ButtonRecognizer {
 public:
  static constexpr uint32_t debounceMs = 30;
  static constexpr uint32_t doublePressMs = 280;
  static constexpr uint32_t longPressMs = 700;

  ButtonGesture sample(bool pressed, uint32_t nowMs);
  bool isIdle() const { return !stable && !waitingForSecond && !raw; }

  // Ignores the press in progress, so the press that woke the watch does nothing else.
  void swallowCurrentPress() { swallowed = true; }

 private:
  bool raw = false;
  bool stable = false;
  bool longReported = false;
  bool waitingForSecond = false;
  bool secondPress = false;
  bool swallowed = false;
  uint32_t rawChangedAt = 0;
  uint32_t pressedAt = 0;
  uint32_t releasedAt = 0;
};

}  // namespace cyborg
