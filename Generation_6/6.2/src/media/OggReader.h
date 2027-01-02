#pragma once

#include <memory>

#include "ByteSource.h"

namespace cyborg {

// Walks one logical stream of an Ogg file, page by page or packet by packet.
class OggReader {
 public:
  static constexpr int64_t unknownPosition = -1;

  bool open(ByteSource& from);  // Chooses the first stream with a coding that openAudio() knows.

  const LargeVector<uint8_t>& firstPacket() const { return identification; }
  bool nextPacket(LargeVector<uint8_t>& packet);  // False at the end of the file.
  int64_t pagePosition() const { return position; }  // The stream's own count of samples at the end of the current page.

  int64_t lastPosition();  // Of the whole stream; reads the end of the file.
  // Goes to the last page that ends before the position, and returns where that page ends, or zero at the start.
  int64_t seek(int64_t wanted);
  uint32_t reachedPageStart() const { return reachedStart; }  // Where the page before the one that seek() stopped at begins.
  void rewind();

 private:
  bool findPage(uint32_t from, uint32_t limit);  // The next page of this stream.
  bool readBody();

  ByteSource* source = nullptr;
  LargeVector<uint8_t> identification;
  uint32_t serial = 0;
  bool isChosen = false;

  uint32_t start = 0, end = 0;  // Of the current page.
  uint32_t reachedStart = 0;
  uint8_t flags = 0;
  int64_t position = unknownPosition;
  int segments = 0, segment = 0;
  uint8_t lengths[255];
  LargeVector<uint8_t> body;
  size_t bodyUsed = 0;
};

}  // namespace cyborg
