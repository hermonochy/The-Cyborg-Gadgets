#pragma once

#include <cstdint>
#include <string>

#include "../core/Sha256.h"
#include "../hardware/FirmwareSlot.h"
#include "../link/Protocol.h"

namespace cyborg {

// Receives a firmware piece by piece into the free half of the flash. Nothing is started that is not complete, does
// not have the expected SHA-256, or was not made for this server.
class FirmwareUpdater {
 public:
  // The position to go on from: not 0 if the same firmware was already under way.
  link::Status begin(uint32_t size, const Digest& expected, uint32_t& position);
  link::Status add(uint32_t offset, const uint8_t* data, size_t length);
  link::Status finish(std::string& problem);
  void abandon();

  bool isActive() const { return slot.isOpen(); }
  uint32_t position() const { return received; }
  uint32_t size() const { return total; }
  uint32_t lastPieceMs() const { return touchedAtMs; }
  uint32_t capacity() const { return slot.capacity(); }

 private:
  void lookForMark(const uint8_t* data, size_t length);

  FirmwareSlot slot;
  Sha256 sha;
  Digest wanted{};
  uint32_t total = 0, received = 0, touchedAtMs = 0;
  size_t markMatched = 0;
  bool hasMark = false;
};

}  // namespace cyborg
