#pragma once

#include <cstdint>

namespace cyborg {

// The SD card on its SPI pins, up to a mounted file system. What is on it is the business of storage/Volume.
// Not to be used from two tasks at once.
class SdCard {
 public:
  enum class Result : uint8_t { Ready, NoCard, NoFileSystem };

  Result on();  // Never formats anything.
  void off();
  bool isOn() const { return drive >= 0; }
  bool answers();  // Reads a sector, past every cache.
  int driveNumber() const { return drive; }  // Of the FAT library.

  // Keeps the card quiet while the chip sleeps and its pins are not driven.
  void holdPins();
  void releasePins();

 private:
  int drive = -1;
};

}  // namespace cyborg
