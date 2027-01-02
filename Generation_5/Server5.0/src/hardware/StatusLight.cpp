#include "StatusLight.h"

#include <Arduino.h>

#include "../config/Board.h"

namespace cyborg {

void StatusLight::begin() {
  if (board::lightPin < 0) return;
  pinMode(board::lightPin, OUTPUT);
  set(false);
}

void StatusLight::set(bool isOn) {
  if (board::lightPin >= 0) digitalWrite(board::lightPin, isOn == board::lightIsOnWhenHigh ? HIGH : LOW);
}

}  // namespace cyborg
