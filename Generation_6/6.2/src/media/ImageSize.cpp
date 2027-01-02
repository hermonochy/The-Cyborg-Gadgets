#include "ImageSize.h"

#include <cstdlib>
#include <cstring>

#include "SvgDecoder.h"

namespace cyborg {

namespace {

uint32_t big16(const uint8_t* d) { return static_cast<uint32_t>(d[0] << 8 | d[1]); }
uint32_t little16(const uint8_t* d) { return static_cast<uint32_t>(d[1] << 8 | d[0]); }
uint32_t big32(const uint8_t* d) { return big16(d) << 16 | big16(d + 2); }
uint32_t little32(const uint8_t* d) { return little16(d + 2) << 16 | little16(d); }

int orientationIn(const uint8_t* data, size_t length) {  // Of an Exif segment.
  if (length < 14 || std::memcmp(data, "Exif\0\0", 6) != 0) return 1;
  const uint8_t* tiff = data + 6;
  length -= 6;
  const bool isLittle = tiff[0] == 'I';
  const auto read16 = [&](size_t at) { return isLittle ? little16(tiff + at) : big16(tiff + at); };
  const size_t folder = isLittle ? little32(tiff + 4) : big32(tiff + 4);
  if (folder + 2 > length) return 1;
  const uint32_t count = read16(folder);
  for (uint32_t index = 0; index < count && folder + 2 + (index + 1) * 12 <= length; ++index) {
    if (read16(folder + 2 + index * 12) == 0x0112) return static_cast<int>(read16(folder + 2 + index * 12 + 8));
  }
  return 1;
}

bool readJpegSize(const uint8_t* data, size_t length, int& width, int& height) {
  int orientation = 1;
  for (size_t at = 2; at + 9 < length;) {
    if (data[at] != 0xFF) return false;
    const uint8_t marker = data[at + 1];
    if (marker == 0xFF) {
      ++at;
      continue;
    }
    const size_t segment = big16(data + at + 2);
    if (marker == 0xE1 && at + 2 + segment <= length && segment > 2) orientation = orientationIn(data + at + 4, segment - 2);
    if (marker >= 0xC0 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC) {
      height = static_cast<int>(big16(data + at + 5));
      width = static_cast<int>(big16(data + at + 7));
      if (orientation == 6 || orientation == 8) {
        const int swapped = width;
        width = height;
        height = swapped;
      }
      return true;
    }
    at += 2 + segment;
  }
  return false;
}

}  // namespace

bool readImageSize(const uint8_t* data, size_t length, int& width, int& height) {
  width = height = 0;
  if (length < 30) return false;
  if (data[0] == 0xFF && data[1] == 0xD8) {
    readJpegSize(data, length, width, height);
  } else if (std::memcmp(data, "\x89PNG", 4) == 0) {
    width = static_cast<int>(big32(data + 16));
    height = static_cast<int>(big32(data + 20));
  } else if (std::memcmp(data, "GIF8", 4) == 0) {
    width = static_cast<int>(little16(data + 6));
    height = static_cast<int>(little16(data + 8));
  } else if (data[0] == 'B' && data[1] == 'M') {
    width = static_cast<int32_t>(little32(data + 18));
    height = std::abs(static_cast<int32_t>(little32(data + 22)));
  } else if (std::memcmp(data, "RIFF", 4) == 0 && std::memcmp(data + 8, "WEBP", 4) == 0) {
    if (std::memcmp(data + 12, "VP8X", 4) == 0) {
      width = static_cast<int>(little16(data + 24) | static_cast<uint32_t>(data[26]) << 16) + 1;
      height = static_cast<int>(little16(data + 27) | static_cast<uint32_t>(data[29]) << 16) + 1;
    } else if (std::memcmp(data + 12, "VP8L", 4) == 0) {
      const uint32_t bits = little32(data + 21);
      width = static_cast<int>(bits & 0x3FFF) + 1;
      height = static_cast<int>((bits >> 14) & 0x3FFF) + 1;
    } else {
      width = static_cast<int>(little16(data + 26) & 0x3FFF);
      height = static_cast<int>(little16(data + 28) & 0x3FFF);
    }
  }
  if (width == 0 && height == 0) readSvgSize(std::string_view(reinterpret_cast<const char*>(data), length), width, height);
  return width > 0 && height > 0 && width <= 65535 && height <= 65535;
}

}  // namespace cyborg
