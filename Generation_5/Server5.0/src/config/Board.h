#pragma once

#include <cstdint>

// Everything that depends on how the server is wired. Boards sold as "ESP32-C3 Super Mini" differ: compare these with
// the print on yours before connecting anything.
namespace cyborg::board {

// Digital touch button. GPIO 0 to 5 are the only pins that can wake the ESP32-C3 from deep sleep.
inline constexpr int buttonPin = 2;
// The level while the button is touched. TTP223 modules give a high one as sold, and a low one with their solder bridge A
// closed. The second suits GPIO 2 better, which should be high while the chip starts. Learned: the opposite of what the
// pin shows when the power comes on, so leave the button alone at that moment.
enum class ButtonLevel : uint8_t { Learned, High, Low };
inline constexpr ButtonLevel buttonLevel = ButtonLevel::Learned;

// SD card on SPI. These are the pins that SD.begin() uses on the Super Mini without being told.
inline constexpr int cardClockPin = 4;
inline constexpr int cardOutPin = 5;     // MISO, from the card.
inline constexpr int cardInPin = 6;      // MOSI, to the card.
inline constexpr int cardSelectPin = 7;  // CS.
inline constexpr uint32_t cardFrequency = 20'000'000;      // Hz.
inline constexpr uint32_t cardSlowFrequency = 4'000'000;   // Tried when the card does not answer at the first.
// A transistor that switches the card's supply, or -1 if there is none.
inline constexpr int cardPowerPin = -1;
inline constexpr bool cardIsOnWhenHigh = false;

// The blue light on the board, or -1.
inline constexpr int lightPin = 8;
inline constexpr bool lightIsOnWhenHigh = false;

// Battery voltage through a divider on an ADC1 pin (GPIO 0 to 4), or -1. The Super Mini has no such divider.
inline constexpr int batteryPin = -1;
inline constexpr float batteryDivider = 2.0f;  // Battery voltage by pin voltage.

// The bare board and most clones have no 32 kHz crystal, so the time is kept by an inaccurate oscillator while asleep.

}  // namespace cyborg::board
