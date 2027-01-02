#include "TouchButton.h"

#include <Arduino.h>

#include "../config/Board.h"
#include "../core/Retained.h"

namespace cyborg {

namespace {

std::function<void()> whenChanged;

}  // namespace

void TouchButton::begin(std::function<void()> changed, bool mayLearn) {
  whenChanged = std::move(changed);
  constexpr bool isLearned = board::buttonLevel == board::ButtonLevel::Learned;
  // The pull keeps the pin at rest if nothing is connected. A module is stronger than it.
  pinMode(board::buttonPin, board::buttonLevel == board::ButtonLevel::High ? INPUT_PULLDOWN : INPUT_PULLUP);
  if (!isLearned) retained().buttonIsHighWhenTouched = board::buttonLevel == board::ButtonLevel::High;
  if (isLearned && mayLearn) {
    delay(2);
    retained().buttonIsHighWhenTouched = digitalRead(board::buttonPin) == LOW;
  }
  attachInterrupt(board::buttonPin, [] { whenChanged(); }, CHANGE);
}

bool TouchButton::isPressed() const { return (digitalRead(board::buttonPin) == HIGH) == (retained().buttonIsHighWhenTouched != 0); }

}  // namespace cyborg
