#pragma once

#include <cstdint>

namespace cyborg {

struct VolumeSpace {
  uint64_t totalBytes = 0;
  uint64_t usedBytes = 0;
};

// The SD card in one-bit SDMMC mode, as wired on this board. There is no card-detect line, so removal
// is noticed by probing.
class SdCard {
 public:
  static constexpr const char* mountPoint = "/sdcard";

  bool mount();
  void unmount();
  bool isMounted() const { return mounted; }
  bool probe();  // Reads a sector to find out whether the card still answers.
  VolumeSpace space() const;
  const char* typeName() const;

 private:
  bool mounted = false;
};

// LittleFS on the storage partition: settings backups, application data and files kept without a card.
class InternalFlash {
 public:
  static constexpr const char* mountPoint = "/flash";

  bool mount();
  bool format();
  bool isMounted() const { return mounted; }
  VolumeSpace space() const;

 private:
  bool mounted = false;
};

}  // namespace cyborg
