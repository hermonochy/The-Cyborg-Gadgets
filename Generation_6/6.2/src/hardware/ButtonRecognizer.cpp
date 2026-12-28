#include "ButtonRecognizer.h"

namespace cyborg {

ButtonGesture ButtonRecognizer::sample(bool pressed, uint32_t nowMs) {
  if (pressed != raw) {
    raw = pressed;
    rawChangedAt = nowMs;
  }
  if (raw != stable && nowMs - rawChangedAt >= debounceMs) {
    stable = raw;
    if (stable) {
      pressedAt = nowMs;
      longReported = false;
      secondPress = waitingForSecond;
      waitingForSecond = false;
    } else if (swallowed) {
      swallowed = false;
      secondPress = false;
    } else if (longReported) {
      secondPress = false;
    } else if (secondPress) {
      secondPress = false;
      return ButtonGesture::DoublePress;
    } else {
      waitingForSecond = true;
      releasedAt = nowMs;
    }
  }
  if (stable && !longReported && !swallowed && nowMs - pressedAt >= longPressMs) {
    longReported = true;
    return ButtonGesture::LongPress;
  }
  if (!stable && !raw && waitingForSecond && nowMs - releasedAt >= doublePressMs) {
    waitingForSecond = false;
    return ButtonGesture::ShortPress;
  }
  return ButtonGesture::None;
}

}  // namespace cyborg
