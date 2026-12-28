#include "PowerChip.h"

#define XPOWERS_CHIP_AXP2101
#include <Wire.h>
#include <XPowersLib.h>

#include "../core/Log.h"

namespace cyborg {

namespace {

constexpr uint16_t motorMillivolts = 3000;

ChargePhase toChargePhase(uint8_t status) {
  switch (status) {
    case XPOWERS_AXP2101_CHG_TRI_STATE:
    case XPOWERS_AXP2101_CHG_PRE_STATE:
      return ChargePhase::Precharge;
    case XPOWERS_AXP2101_CHG_CC_STATE:
      return ChargePhase::ConstantCurrent;
    case XPOWERS_AXP2101_CHG_CV_STATE:
      return ChargePhase::ConstantVoltage;
    case XPOWERS_AXP2101_CHG_DONE_STATE:
      return ChargePhase::Full;
    default:
      return ChargePhase::NotCharging;
  }
}

}  // namespace

PowerChip::PowerChip(I2cBus& i2cBus) : bus(i2cBus) {}
PowerChip::~PowerChip() = default;

bool PowerChip::begin() {
  LockGuard guard(bus.mutex());
  auto candidate = std::make_unique<XPowersAXP2101>();
  if (!candidate->begin(Wire, AXP2101_SLAVE_ADDRESS, -1, -1)) {
    logError("power", "AXP2101 did not answer");
    return false;
  }
  chip = std::move(candidate);
  chip->disableIRQ(XPOWERS_AXP2101_ALL_IRQ);
  chip->clearIrqStatus();
  chip->setChargeTargetVoltage(XPOWERS_AXP2101_CHG_VOL_4V2);
  chip->enableTemperatureMeasure();
  chip->enableBattDetection();
  chip->enableVbusVoltageMeasure();
  chip->enableBattVoltageMeasure();
  chip->enableSystemVoltageMeasure();
  // A six second hold cuts power in hardware, well clear of the software long press.
  chip->setPowerKeyPressOffTime(XPOWERS_POWEROFF_6S);
  chip->setLongPressPowerOFF();
  chip->enableLongPressShutdown();
  if (!chip->isEnableALDO3()) {  // The motor's supply.
    chip->setALDO3Voltage(motorMillivolts);
    chip->enableALDO3();
  }
  return true;
}

BatteryReading PowerChip::read() {
  BatteryReading reading;
  if (!chip) return reading;
  LockGuard guard(bus.mutex());
  reading.available = true;
  reading.present = chip->isBatteryConnect();
  reading.usbPower = chip->isVbusIn();
  reading.charging = chip->isCharging();
  reading.phase = toChargePhase(chip->getChargerStatus());
  reading.chipTemperature = chip->getTemperature();
  if (reading.present) {
    reading.millivolts = chip->getBattVoltage();
    const int percent = chip->getBatteryPercent();
    reading.percent = static_cast<uint8_t>(percent < 0 ? 0 : percent > 100 ? 100 : percent);
  }
  return reading;
}

void PowerChip::powerOff() {
  if (!chip) return;
  LockGuard guard(bus.mutex());
  chip->shutdown();
}

}  // namespace cyborg
