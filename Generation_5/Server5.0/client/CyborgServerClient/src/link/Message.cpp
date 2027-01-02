#include "Message.h"

#include <algorithm>

namespace cyborg::link {

uint32_t crc32(const void* data, size_t length, uint32_t previous) {
  static constexpr uint32_t table[16] = {0x00000000, 0x1DB71064, 0x3B6E20C8, 0x26D930AC, 0x76DC4190, 0x6B6B51F4, 0x4DB26158, 0x5005713C,
                                         0xEDB88320, 0xF00F9344, 0xD6D6A3E8, 0xCB61B38C, 0x9B64C2B0, 0x86D3D2D4, 0xA00AE278, 0xBDBDF21C};
  uint32_t value = ~previous;
  const uint8_t* bytes = static_cast<const uint8_t*>(data);
  for (size_t index = 0; index < length; ++index) {
    value ^= bytes[index];
    value = table[value & 15] ^ (value >> 4);
    value = table[value & 15] ^ (value >> 4);
  }
  return ~value;
}

Header readHeader(const uint8_t* message) {
  ByteReader reader(message, headerSize);
  Header header;
  header.version = reader.u8();
  header.kind = static_cast<Kind>(reader.u8());
  header.id = reader.u16();
  header.service = reader.u8();
  header.operation = reader.u8();
  header.status = static_cast<Status>(reader.u8());
  reader.u8();  // Reserved.
  header.length = reader.u16();
  return header;
}

size_t sealMessage(uint8_t* message, const Header& header) {
  ByteWriter(message, headerSize)
      .u8(header.version)
      .u8(static_cast<uint8_t>(header.kind))
      .u16(header.id)
      .u8(header.service)
      .u8(header.operation)
      .u8(static_cast<uint8_t>(header.status))
      .u8(0)
      .u16(header.length);
  const size_t covered = headerSize + header.length;
  ByteWriter(message + covered, checksumSize).u32(crc32(message, covered));
  return covered + checksumSize;
}

bool isIntact(const uint8_t* message, size_t length) {
  if (length < headerSize + checksumSize || readHeader(message).length != length - headerSize - checksumSize) return false;
  return ByteReader(message + length - checksumSize, checksumSize).u32() == crc32(message, length - checksumSize);
}

size_t FrameCutter::next(const uint8_t* message, size_t length, size_t& offset, uint8_t* frame, size_t longestFrame) {
  const size_t part = std::min(length - offset, longestFrame - 1);
  frame[0] = static_cast<uint8_t>((offset == 0 ? firstFrame : 0) | (offset + part == length ? lastFrame : 0) | counter);
  std::copy_n(message + offset, part, frame + 1);
  offset += part;
  counter = (counter + 1) & frameCounter;
  return part + 1;
}

void FrameCutter::undo(size_t& offset, size_t frameLength) {
  offset -= frameLength - 1;
  counter = (counter - 1) & frameCounter;
}

void FrameCollector::provide(uint8_t* buffer, size_t capacity) {
  target = buffer;
  room = capacity;
}

void FrameCollector::restart() {
  used = 0;
  isInside = false;
  isSkipping = false;
}

FrameCollector::Result FrameCollector::add(const uint8_t* frame, size_t length) {
  if (length < 2) return Result::Broken;
  const uint8_t mark = frame[0];
  const bool isFirst = (mark & firstFrame) != 0;
  const bool isExpected = !isSynchronised || (mark & frameCounter) == counter;
  counter = static_cast<uint8_t>((mark + 1) & frameCounter);
  isSynchronised = true;
  if (!isExpected || isFirst == isInside) {
    restart();
    return Result::Broken;
  }
  if (isFirst) {
    isInside = true;
    isSkipping = target == nullptr;
  }
  const uint8_t* part = frame + 1;
  const size_t size = length - 1;
  if (used < headerSize) std::copy_n(part, std::min(size, headerSize - used), beginning + used);
  if (!isSkipping && used + size > room) {
    restart();
    return Result::Broken;
  }
  if (!isSkipping) std::copy_n(part, size, target + used);
  used += size;
  if (!(mark & lastFrame)) return Result::NeedsMore;
  isInside = false;
  return Result::Complete;
}

}  // namespace cyborg::link
