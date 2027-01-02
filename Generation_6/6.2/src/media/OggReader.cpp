#include "OggReader.h"

#include "../core/Rtos.h"
#include "ByteOrder.h"

namespace cyborg {

namespace {

constexpr size_t headerBytes = 27;
constexpr uint32_t searchBlock = 4096;
constexpr uint32_t longestPage = 65307;
constexpr size_t longestPacket = 1024 * 1024;
constexpr uint8_t continuesPacket = 1;

bool isKnown(const LargeVector<uint8_t>& packet) {
  return (packet.size() >= 7 && std::memcmp(packet.data(), "\x01vorbis", 7) == 0) || (packet.size() >= 19 && std::memcmp(packet.data(), "OpusHead", 8) == 0) ||
         (packet.size() >= 5 && std::memcmp(packet.data(), "\x7F" "FLAC", 5) == 0);
}

}  // namespace

bool OggReader::open(ByteSource& from) {
  source = &from;
  uint32_t cursor = 0;
  for (int page = 0; page < 8; ++page) {
    if (!findPage(cursor, cursor + longestPage)) return false;
    cursor = end;
    if (!readBody()) return false;
    identification = body;
    if (!isKnown(identification)) continue;
    isChosen = true;
    return true;
  }
  return false;
}

bool OggReader::findPage(uint32_t from, uint32_t limit) {
  uint8_t block[searchBlock + 3];
  limit = std::min(limit, source->size());
  while (from + headerBytes <= source->size() && from < limit) {
    if (!source->seek(from)) return false;
    const size_t received = source->read(block, sizeof(block));
    if (received < headerBytes) return false;
    size_t at = 0;
    while (at + 4 <= received && std::memcmp(block + at, "OggS", 4) != 0) ++at;
    if (at + 4 > received) {
      from += static_cast<uint32_t>(received - 3);
      breathe();
      continue;
    }
    from += static_cast<uint32_t>(at);
    uint8_t header[headerBytes];
    if (!source->seek(from) || !source->readExactly(header, sizeof(header))) return false;
    const uint32_t stream = readLittle32(header + 14);
    const int count = header[26];
    if (header[4] != 0 || !source->readExactly(lengths, static_cast<size_t>(count))) {
      ++from;
      continue;
    }
    uint32_t bytes = 0;
    for (int index = 0; index < count; ++index) bytes += lengths[index];
    start = from;
    end = from + static_cast<uint32_t>(headerBytes) + static_cast<uint32_t>(count) + bytes;
    if (isChosen && stream != serial) {
      from = std::min(end, source->size());
      continue;
    }
    serial = stream;
    flags = header[5];
    position = static_cast<int64_t>(static_cast<uint64_t>(readLittle32(header + 6)) | static_cast<uint64_t>(readLittle32(header + 10)) << 32);
    segments = count;
    segment = 0;
    return true;
  }
  return false;
}

bool OggReader::readBody() {
  const uint32_t length = end - start - static_cast<uint32_t>(headerBytes) - static_cast<uint32_t>(segments);
  body.resize(length);
  bodyUsed = 0;
  return end <= source->size() && source->seek(end - length) && source->readExactly(body.data(), length);
}

void OggReader::rewind() {
  end = 0;
  segments = segment = 0;
}

bool OggReader::nextPacket(LargeVector<uint8_t>& packet) {
  packet.clear();
  bool isComplete = false;
  while (!isComplete) {
    if (segment >= segments) {
      if (!findPage(end, source->size()) || !readBody()) return false;
      if (!packet.empty() && !(flags & continuesPacket)) packet.clear();
      if (packet.empty() && flags & continuesPacket) {  // The start of this packet was not seen.
        while (segment < segments && lengths[segment] == 255) bodyUsed += lengths[segment++];
        if (segment < segments) bodyUsed += lengths[segment++];
        if (segment >= segments) continue;
      }
    }
    while (segment < segments && !isComplete) {
      const size_t length = lengths[segment++];
      if (packet.size() + length > longestPacket) return false;
      packet.insert(packet.end(), body.begin() + static_cast<std::ptrdiff_t>(bodyUsed), body.begin() + static_cast<std::ptrdiff_t>(bodyUsed + length));
      bodyUsed += length;
      isComplete = length < 255;
    }
  }
  return true;
}

int64_t OggReader::lastPosition() {
  int64_t last = 0;
  for (uint32_t reach = longestPage; last == 0; reach *= 4) {
    uint32_t cursor = source->size() > reach ? source->size() - reach : 0;
    while (findPage(cursor, source->size())) {
      if (position > last) last = position;
      cursor = end;
    }
    if (reach >= source->size()) break;
  }
  rewind();
  return last;
}

int64_t OggReader::seek(int64_t wanted) {
  uint32_t low = 0, high = source->size();
  int64_t reached = 0;
  uint32_t best = 0;
  reachedStart = 0;
  while (high - low > longestPage) {
    const uint32_t middle = low + (high - low) / 2;
    if (!findPage(middle, high) || position < 0) {
      high = middle;
      continue;
    }
    if (position < wanted) {
      low = end;
      best = end;
      reached = position;
      reachedStart = start;
    } else {
      high = middle;
    }
  }
  for (uint32_t cursor = low; findPage(cursor, source->size()); cursor = end) {
    if (position >= wanted) break;
    if (position < 0) continue;
    best = end;
    reached = position;
    reachedStart = start;
  }
  end = best;
  segments = segment = 0;
  return reached;
}

}  // namespace cyborg
