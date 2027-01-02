// A named guard, because server and client library each bring their own copy of this file.
#ifndef CYBORG_LINK_MESSAGE_H
#define CYBORG_LINK_MESSAGE_H

#include "Bytes.h"
#include "Protocol.h"

namespace cyborg::link {

uint32_t crc32(const void* data, size_t length, uint32_t previous = 0);

struct Header {
  uint8_t version = protocolVersion;
  Kind kind = Kind::Request;
  uint16_t id = 0;  // Chosen by the gadget; the answer carries the same.
  uint8_t service = 0;
  uint8_t operation = 0;
  Status status = Status::Ok;
  uint16_t length = 0;  // Of the payload.
};

Header readHeader(const uint8_t* message);
// Fills in the header and the checksum around a payload that stands at message + headerSize. Returns the whole length.
size_t sealMessage(uint8_t* message, const Header& header);
// Whether length and checksum are right.
bool isIntact(const uint8_t* message, size_t length);

// Messages travel in frames, as long as one Bluetooth packet can be. Each starts with a byte that says whether it is the
// first or last of its message and carries a counter, by which a lost frame is noticed.
inline constexpr uint8_t firstFrame = 0x80, lastFrame = 0x40, frameCounter = 0x3F;

class FrameCutter {
 public:
  // The next frame of the message, written to frame; returns its length. isLast tells when the message is through.
  size_t next(const uint8_t* message, size_t length, size_t& offset, uint8_t* frame, size_t longestFrame);
  // Takes back the last frame, which could not be sent.
  void undo(size_t& offset, size_t frameLength);

 private:
  uint8_t counter = 0;
};

class FrameCollector {
 public:
  enum class Result : uint8_t { NeedsMore, Complete, Broken };

  // The buffer for the message that comes next, or none: then the message is skipped, but its header is kept.
  void provide(uint8_t* buffer, size_t capacity);
  bool isAtStart() const { return used == 0; }
  Result add(const uint8_t* frame, size_t length);
  size_t size() const { return used; }
  bool wasSkipped() const { return isSkipping; }
  const uint8_t* start() const { return beginning; }
  void restart();

 private:
  uint8_t* target = nullptr;
  size_t room = 0, used = 0;
  uint8_t beginning[headerSize] = {};
  uint8_t counter = 0;
  bool isSkipping = false, isInside = false, isSynchronised = false;
};

}  // namespace cyborg::link

#endif  // CYBORG_LINK_MESSAGE_H
