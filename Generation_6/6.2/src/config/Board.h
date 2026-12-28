#pragma once

#include <cstdint>

// Waveshare ESP32-S3-Touch-AMOLED-2.06. Sources: Waveshare's pin_config.h and examples,
// the V1.0 schematic, and the factory firmware for the two buttons and the motor.
namespace cyborg::board {

inline constexpr int screenWidth = 410;
inline constexpr int screenHeight = 502;
inline constexpr int screenCornerRadius = 95;  // Estimated from product photographs.

inline constexpr int lcdData0 = 4;
inline constexpr int lcdData1 = 5;
inline constexpr int lcdData2 = 6;
inline constexpr int lcdData3 = 7;
inline constexpr int lcdClock = 11;
inline constexpr int lcdSelect = 12;
inline constexpr int lcdReset = 8;
inline constexpr int lcdTearing = 13;
inline constexpr int lcdColumnOffset = 22;

inline constexpr int i2cData = 15;
inline constexpr int i2cClock = 14;
inline constexpr uint32_t i2cFrequency = 400000;

inline constexpr int touchInterrupt = 38;  // Not RTC-capable: wakes light sleep only.
inline constexpr int touchReset = 9;
inline constexpr uint8_t touchAddressFocalTech = 0x38;
inline constexpr uint8_t touchAddressHynitron = 0x15;

inline constexpr int sdClock = 2;
inline constexpr int sdCommand = 1;
inline constexpr int sdData = 3;

inline constexpr int bootButton = 0;    // Active low, external pull-up.
inline constexpr int powerButton = 10;  // SYS_OUT: active high through an inverter on the PWR key.

inline constexpr int imuInterrupt = 21;  // RTC-capable: can wake deep sleep.
inline constexpr int rtcInterrupt = 39;  // Not RTC-capable, so alarms wake the chip through its own timer.
inline constexpr int motor = 18;

inline constexpr int audioMasterClock = 16;
inline constexpr int audioBitClock = 41;
inline constexpr int audioWordSelect = 45;
inline constexpr int audioDataOut = 40;
inline constexpr int audioDataIn = 42;
inline constexpr int audioAmplifier = 46;
inline constexpr uint8_t speakerCodecAddress = 0x18;
inline constexpr uint8_t microphoneCodecAddress = 0x40;

}  // namespace cyborg::board
