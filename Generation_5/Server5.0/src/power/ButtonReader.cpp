#include "ButtonReader.h"

namespace cyborg {

ButtonReader::Press ButtonReader::update(bool isPressed, uint32_t nowMs) {
  if (isPressed != isLevelPressed) {
    isLevelPressed = isPressed;
    levelSinceMs = nowMs;
  }
  if (isLevelPressed != isDown && nowMs - levelSinceMs >= debounceMs) {
    isDown = isLevelPressed;
    changedAtMs = levelSinceMs;
    if (isDown) {
      isUsedUp = false;
    } else if (!isUsedUp) {
      return Press::Short;
    }
  }
  if (isDown && !isUsedUp && nowMs - changedAtMs >= longMs) {
    isUsedUp = true;
    return Press::Long;
  }
  return Press::None;
}

void ButtonReader::ignoreUntilReleased(uint32_t nowMs) {
  isLevelPressed = isDown = isUsedUp = true;
  levelSinceMs = changedAtMs = nowMs - stuckMs;
}

}  // namespace cyborg
