#include "Touch.h"

#include <Arduino.h>

#include "../config/Board.h"
#include "../core/Log.h"

namespace cyborg {

namespace {

constexpr uint8_t reportRegister = 0x02;
constexpr uint8_t focalTechPowerRegister = 0xA5;
constexpr uint8_t focalTechActive = 0x00;
constexpr uint8_t focalTechMonitor = 0x01;
constexpr uint8_t focalTechHibernate = 0x03;
constexpr uint32_t contactTimeoutMs = 120;

}  // namespace

bool Touch::begin(std::function<void()> whenTouched) {
  touched = std::move(whenTouched);
  pinMode(board::touchReset, OUTPUT);
  digitalWrite(board::touchReset, LOW);
  sleepMs(20);
  digitalWrite(board::touchReset, HIGH);
  sleepMs(120);

  // Hynitron is probed first because the reset above also wakes it from its idle state.
  if (bus.isPresent(board::touchAddressHynitron)) {
    address = board::touchAddressHynitron;
  } else if (bus.isPresent(board::touchAddressFocalTech)) {
    address = board::touchAddressFocalTech;
  } else {
    logError("touch", "no controller answered at 0x15 or 0x38");
    return false;
  }
  setLowPower(false);
  pinMode(board::touchInterrupt, INPUT_PULLUP);
  attachInterruptArg(board::touchInterrupt, handleInterrupt, this, FALLING);
  logInfo("touch", "found %s", controllerName());
  return true;
}

void IRAM_ATTR Touch::handleInterrupt(void* context) {
  auto* touch = static_cast<Touch*>(context);
  touch->pending = true;
  touch->lastInterruptMs = millis();
  if (touch->touched) touch->touched();
}

bool Touch::read(TouchPoint& point) {
  if (address == 0) return false;
  if (address == board::touchAddressFocalTech) {
    // The controller keeps its last report after release, so a report only counts near an interrupt.
    const bool recent = millis() - lastInterruptMs < contactTimeoutMs || digitalRead(board::touchInterrupt) == LOW;
    if (!pending && !recent) return false;
    pending = false;
  }
  uint8_t report[5];
  if (!bus.read(address, reportRegister, report, sizeof(report))) return false;
  const uint8_t contacts = report[0] & 0x0F;
  const uint8_t event = report[1] >> 6;  // 0 down, 1 up, 2 contact, 3 none
  if (contacts == 0 || contacts > 2 || event == 1 || event == 3) return false;
  point.x = static_cast<int16_t>(constrain(((report[1] & 0x0F) << 8) | report[2], 0, board::screenWidth - 1));
  point.y = static_cast<int16_t>(constrain(((report[3] & 0x0F) << 8) | report[4], 0, board::screenHeight - 1));
  return true;
}

void Touch::setLowPower(bool enabled) {
  if (address == board::touchAddressFocalTech) bus.write(address, focalTechPowerRegister, enabled ? focalTechMonitor : focalTechActive);
}

void Touch::hibernate() {
  if (address == board::touchAddressFocalTech) bus.write(address, focalTechPowerRegister, focalTechHibernate);
}

const char* Touch::controllerName() const {
  if (address == board::touchAddressFocalTech) return "FocalTech (0x38)";
  if (address == board::touchAddressHynitron) return "CST820B (0x15)";
  return "none";
}

}  // namespace cyborg
