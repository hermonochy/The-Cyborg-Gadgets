#include "JpegHeader.h"

#include <cstring>

namespace cyborg {

namespace {

constexpr uint16_t orientationTag = 0x0112;

struct ExifReader {
  const uint8_t* data;
  size_t length;
  bool isLittle;

  uint32_t number(size_t at, int bytes) const {
    if (at + bytes > length) return 0;
    uint32_t value = 0;
    for (int index = 0; index < bytes; ++index) value |= static_cast<uint32_t>(data[at + index]) << 8 * (isLittle ? index : bytes - 1 - index);
    return value;
  }
};

int degreesFromExif(const uint8_t* tiff, size_t length) {
  if (length < 14) return 0;
  const ExifReader exif{tiff, length, tiff[0] == 'I'};
  const size_t directory = exif.number(4, 4), entries = exif.number(directory, 2);
  for (size_t index = 0; index < entries && index < 64; ++index) {
    const size_t entry = directory + 2 + index * 12;
    if (exif.number(entry, 2) != orientationTag) continue;
    const uint32_t orientation = exif.number(entry + 8, 2);
    return orientation == 3 ? 180 : orientation == 6 ? 90 : orientation == 8 ? 270 : 0;
  }
  return 0;
}

}  // namespace

JpegHeader readJpegHeader(const uint8_t* data, size_t length) {
  JpegHeader header;
  if (length < 4 || data[0] != 0xFF || data[1] != 0xD8) return header;
  for (size_t at = 2; at + 9 < length;) {
    if (data[at] != 0xFF) return header;
    const uint8_t marker = data[at + 1];
    if (marker == 0xFF) {  // Padding.
      ++at;
      continue;
    }
    const size_t segment = static_cast<size_t>(data[at + 2]) << 8 | data[at + 3];
    const uint8_t* body = data + at + 4;
    const size_t held = length - at - 4, bodyLength = segment < 2 ? 0 : segment - 2 < held ? segment - 2 : held;
    const bool isFrame = marker >= 0xC0 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC;
    if (isFrame && bodyLength >= 5) {
      header.height = body[1] << 8 | body[2];
      header.width = body[3] << 8 | body[4];
      return header;
    }
    if (marker == 0xE0 && bodyLength >= 12 && std::memcmp(body, "JFIF", 5) == 0 && body[7] == 0) {
      const int across = body[8] << 8 | body[9], down = body[10] << 8 | body[11];
      if (across > 0 && down > 0) header.pixelAspect = static_cast<double>(across) / down;
    }
    if (marker == 0xE1 && bodyLength > 6 && std::memcmp(body, "Exif", 5) == 0) header.clockwiseDegrees = degreesFromExif(body + 6, bodyLength - 6);
    if (marker == 0xDA) return header;
    at += 2 + segment;
  }
  return header;
}

}  // namespace cyborg
