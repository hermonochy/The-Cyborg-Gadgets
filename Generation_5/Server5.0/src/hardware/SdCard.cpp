#include "SdCard.h"

#include <Arduino.h>
#include <SPI.h>
#include <driver/gpio.h>
#include <sd_diskio.h>

#include "../config/Board.h"

namespace cyborg {

namespace {

constexpr uint8_t noDrive = 0xFF;
constexpr const char* mountPoint = "/sd";
constexpr uint8_t filesByStandardCalls = 1;  // The server talks to the FAT library itself.
const gpio_num_t selectPin = static_cast<gpio_num_t>(board::cardSelectPin);

void setPower(bool isOn) {
  if (board::cardPowerPin < 0) return;
  pinMode(board::cardPowerPin, OUTPUT);
  digitalWrite(board::cardPowerPin, isOn == board::cardIsOnWhenHigh ? HIGH : LOW);
}

}  // namespace

SdCard::Result SdCard::on() {
  off();
  setPower(true);
  if (board::cardPowerPin >= 0) delay(20);
  pinMode(board::cardSelectPin, OUTPUT);
  digitalWrite(board::cardSelectPin, HIGH);
  SPI.begin(board::cardClockPin, board::cardOutPin, board::cardInPin, board::cardSelectPin);
  Result result = Result::NoCard;
  for (const uint32_t frequency : {board::cardFrequency, board::cardSlowFrequency}) {
    const uint8_t number = sdcard_init(board::cardSelectPin, &SPI, static_cast<int>(frequency));
    if (number == noDrive) break;
    if (sdcard_mount(number, mountPoint, filesByStandardCalls, false)) {
      drive = number;
      return Result::Ready;
    }
    uint8_t sector[512];
    if (sd_read_raw(number, sector, 0)) result = Result::NoFileSystem;
    sdcard_uninit(number);
  }
  SPI.end();
  setPower(false);
  return result;
}

void SdCard::off() {
  if (drive < 0) return;
  sdcard_unmount(static_cast<uint8_t>(drive));
  sdcard_uninit(static_cast<uint8_t>(drive));
  drive = -1;
  SPI.end();
  setPower(false);
}

bool SdCard::answers() {
  uint8_t sector[512];
  return drive >= 0 && sd_read_raw(static_cast<uint8_t>(drive), sector, 0);
}

void SdCard::holdPins() {
  // A card without power would draw some through this line.
  if (board::cardPowerPin >= 0 && drive < 0) return pinMode(board::cardSelectPin, INPUT);
  // A card whose select line floats may take noise for commands, and never comes to rest.
  pinMode(board::cardSelectPin, OUTPUT);
  digitalWrite(board::cardSelectPin, HIGH);
  gpio_hold_en(selectPin);
  gpio_deep_sleep_hold_en();
}

void SdCard::releasePins() {
  gpio_deep_sleep_hold_dis();
  gpio_hold_dis(selectPin);
}

}  // namespace cyborg
