#include "PngWriter.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

#include "../core/Rtos.h"
#include "Deflater.h"

namespace cyborg {

namespace {

enum Filter : uint8_t { None = 0, Sub = 1, Up = 2 };

uint32_t updateChecksum(uint32_t crc, const uint8_t* data, size_t length) {
  static constexpr uint32_t table[16] = {0x00000000, 0x1DB71064, 0x3B6E20C8, 0x26D930AC, 0x76DC4190, 0x6B6B51F4, 0x4DB26158, 0x5005713C,
                                         0xEDB88320, 0xF00F9344, 0xD6D6A3E8, 0xCB61B38C, 0x9B64C2B0, 0x86D3D2D4, 0xA00AE278, 0xBDBDF21C};
  for (size_t index = 0; index < length; ++index) {
    crc ^= data[index];
    crc = crc >> 4 ^ table[crc & 15];
    crc = crc >> 4 ^ table[crc & 15];
  }
  return crc;
}

void putBig32(uint8_t* target, uint32_t value) {
  for (int index = 0; index < 4; ++index) target[index] = static_cast<uint8_t>(value >> (24 - 8 * index));
}

bool writeChunk(OpenFile& file, const char* type, const uint8_t* data, size_t length) {
  uint8_t head[8], tail[4];
  putBig32(head, static_cast<uint32_t>(length));
  std::memcpy(head + 4, type, 4);
  uint32_t crc = updateChecksum(0xFFFFFFFF, head + 4, 4);
  crc = updateChecksum(crc, data, length);
  putBig32(tail, ~crc);
  return file.write(head, sizeof(head)) && (length == 0 || file.write(data, length)) && file.write(tail, sizeof(tail));
}

}  // namespace

bool writePng(OpenFile& file, const uint16_t* pixels, int width, int height) {
  constexpr uint8_t signature[] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
  uint8_t header[13] = {};
  putBig32(header, static_cast<uint32_t>(width));
  putBig32(header + 4, static_cast<uint32_t>(height));
  header[8] = 8;  // Bits per channel.
  header[9] = 2;  // Red, green and blue.
  if (!file.write(signature, sizeof(signature)) || !writeChunk(file, "IHDR", header, sizeof(header))) return false;

  Deflater deflater([&file](const uint8_t* data, size_t length) { return writeChunk(file, "IDAT", data, length); });
  const size_t rowBytes = static_cast<size_t>(width) * 3;
  const HeapArray<uint8_t> rows = allocateLarge<uint8_t>(rowBytes * 2 + (rowBytes + 1) * 2);
  if (!rows || !deflater.begin()) return false;
  uint8_t *current = rows.get(), *previous = current + rowBytes, *sub = previous + rowBytes, *up = sub + rowBytes + 1;
  std::fill_n(rows.get(), rowBytes * 2, uint8_t{0});
  sub[0] = Sub;
  up[0] = Up;
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      const uint16_t pixel = pixels[static_cast<size_t>(y) * width + x];
      const int red = pixel >> 11, green = pixel >> 5 & 63, blue = pixel & 31;
      current[x * 3] = static_cast<uint8_t>(red << 3 | red >> 2);
      current[x * 3 + 1] = static_cast<uint8_t>(green << 2 | green >> 4);
      current[x * 3 + 2] = static_cast<uint8_t>(blue << 3 | blue >> 2);
    }
    // The filter with the smaller sum of differences usually compresses better.
    uint32_t subSum = 0, upSum = 0;
    for (size_t index = 0; index < rowBytes; ++index) {
      sub[index + 1] = static_cast<uint8_t>(current[index] - (index >= 3 ? current[index - 3] : 0));
      up[index + 1] = static_cast<uint8_t>(current[index] - previous[index]);
      subSum += static_cast<uint32_t>(std::abs(static_cast<int8_t>(sub[index + 1])));
      upSum += static_cast<uint32_t>(std::abs(static_cast<int8_t>(up[index + 1])));
    }
    if (!deflater.write(subSum < upSum ? sub : up, rowBytes + 1)) return false;
    std::swap(current, previous);
    if (y % 8 == 7) breathe();
  }
  return deflater.finish() && writeChunk(file, "IEND", nullptr, 0);
}

}  // namespace cyborg
