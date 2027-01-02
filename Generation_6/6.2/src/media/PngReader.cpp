#include "PngReader.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>

#include "../core/Rtos.h"
#include "ByteOrder.h"
#include "Inflater.h"

namespace cyborg {

namespace {

constexpr int widest = 32000;

struct Pass {
  int left, top, across, down;
};
constexpr Pass interlaced[7] = {{0, 0, 8, 8}, {4, 0, 8, 8}, {0, 4, 4, 8}, {2, 0, 4, 4}, {0, 2, 2, 4}, {1, 0, 2, 2}, {0, 1, 1, 2}};
constexpr Pass plain[1] = {{0, 0, 1, 1}};

class Reader {
 public:
  Reader(DecodedImage& target, const std::atomic<bool>& stop, uint16_t behind) : image(target), cancelled(stop), background(behind) {}

  ImageError begin(const uint8_t* header, size_t maximumPixels) {
    width = static_cast<int>(readBig32(header));
    height = static_cast<int>(readBig32(header + 4));
    bits = header[8];
    kind = header[9];
    isInterlaced = header[12] == 1;
    const bool isKnown = (kind == 0 && (bits == 1 || bits == 2 || bits == 4 || bits == 8 || bits == 16)) || (kind == 3 && (bits == 1 || bits == 2 || bits == 4 || bits == 8)) || ((kind == 2 || kind == 4 || kind == 6) && (bits == 8 || bits == 16));
    if (width < 1 || height < 1 || !isKnown || header[10] != 0 || header[11] != 0 || header[12] > 1) return ImageError::Damaged;
    if (width > widest || height > widest) return ImageError::TooLarge;
    channels = kind == 2 ? 3 : kind == 4 ? 2 : kind == 6 ? 4 : 1;
    while (static_cast<size_t>(width / factor) * (height / factor) > maximumPixels) ++factor;
    image.sourceWidth = width;
    image.sourceHeight = height;
    image.width = std::max(1, width / factor);
    image.height = std::max(1, height / factor);
    image.pixels = allocateLarge<uint16_t>(static_cast<size_t>(image.width) * image.height);
    if (!image.pixels) return ImageError::NoMemory;
    std::fill_n(image.pixels.get(), static_cast<size_t>(image.width) * image.height, background);
    const size_t longest = (static_cast<size_t>(width) * channels * bits + 7) / 8 + 1;
    row.resize(longest);
    above.resize(longest);
    sums.resize(isInterlaced ? 0 : static_cast<size_t>(image.width) * 4);
    palette.fill(0xFF000000);
    startPass();
    return ImageError::None;
  }

  void readPalette(const uint8_t* data, size_t length) {
    for (size_t index = 0; index < std::min<size_t>(256, length / 3); ++index) palette[index] = (palette[index] & 0xFF000000) | static_cast<uint32_t>(data[index * 3]) << 16 | static_cast<uint32_t>(data[index * 3 + 1]) << 8 | data[index * 3 + 2];
  }
  void readTransparency(const uint8_t* data, size_t length) {
    if (kind == 3) {
      for (size_t index = 0; index < std::min<size_t>(256, length); ++index) palette[index] = (palette[index] & 0xFFFFFF) | static_cast<uint32_t>(data[index]) << 24;
    } else if (length >= static_cast<size_t>(channels) * 2) {
      hasKey = true;
      for (int channel = 0; channel < channels; ++channel) key[channel] = data[channel * 2] << 8 | data[channel * 2 + 1];
    }
  }

  // Unpacked data in pieces of any size. False when nothing more is needed.
  bool write(const uint8_t* data, size_t length) {
    while (length > 0 && !isDone) {
      const size_t count = std::min(length, rowBytes - filled);
      std::memcpy(row.data() + filled, data, count);
      filled += count;
      data += count;
      length -= count;
      if (filled < rowBytes) break;
      filled = 0;
      if (!finishRow()) return false;
    }
    return !isDone && !cancelled;
  }
  bool hasRows = false;

 private:
  const Pass& current() const { return isInterlaced ? interlaced[pass] : plain[0]; }

  void startPass() {
    const int passes = isInterlaced ? 7 : 1;
    for (; pass < passes; ++pass) {
      const Pass& now = current();
      columns = (width - now.left + now.across - 1) / now.across;
      rows = (height - now.top + now.down - 1) / now.down;
      if (columns > 0 && rows > 0 && width > now.left && height > now.top) break;
    }
    isDone = pass >= passes;
    if (isDone) return;
    rowBytes = (static_cast<size_t>(columns) * channels * bits + 7) / 8 + 1;
    line = 0;
    std::fill(above.begin(), above.end(), 0);
  }

  bool finishRow() {
    const size_t step = std::max(1, channels * bits / 8);
    uint8_t* const now = row.data() + 1;
    const uint8_t* const up = above.data() + 1;
    const size_t length = rowBytes - 1;
    switch (row[0]) {
      case 0:
        break;
      case 1:
        for (size_t at = step; at < length; ++at) now[at] = static_cast<uint8_t>(now[at] + now[at - step]);
        break;
      case 2:
        for (size_t at = 0; at < length; ++at) now[at] = static_cast<uint8_t>(now[at] + up[at]);
        break;
      case 3:
        for (size_t at = 0; at < length; ++at) now[at] = static_cast<uint8_t>(now[at] + ((at >= step ? now[at - step] : 0) + up[at]) / 2);
        break;
      case 4:
        for (size_t at = 0; at < length; ++at) {
          const int a = at >= step ? now[at - step] : 0, b = up[at], c = at >= step ? up[at - step] : 0;
          const int pa = std::abs(b - c), pb = std::abs(a - c), pc = std::abs(a + b - 2 * c);
          now[at] = static_cast<uint8_t>(now[at] + (pa <= pb && pa <= pc ? a : pb <= pc ? b : c));
        }
        break;
      default:
        return false;
    }
    if (line % 16 == 0) breathe();
    place(now);
    hasRows = true;
    std::swap(row, above);
    if (++line == rows) {
      ++pass;
      startPass();
    }
    return true;
  }

  uint32_t pixelAt(const uint8_t* data, int x) const {
    if (bits < 8) {
      const int bit = x * bits, value = data[bit >> 3] >> (8 - bits - (bit & 7)) & ((1 << bits) - 1);
      if (kind == 3) return palette[static_cast<size_t>(value)];
      const uint32_t grey = static_cast<uint32_t>(value * 255 / ((1 << bits) - 1));
      return (hasKey && value == key[0] ? 0 : 0xFF000000) | grey << 16 | grey << 8 | grey;
    }
    const int bytes = bits / 8;
    const uint8_t* const sample = data + static_cast<size_t>(x) * channels * bytes;
    if (kind == 3) return palette[sample[0]];
    const auto channel = [&](int index) { return static_cast<uint32_t>(sample[index * bytes]); };
    bool isKey = hasKey;
    for (int index = 0; index < channels && isKey; ++index) isKey = (bytes == 2 ? sample[index * 2] << 8 | sample[index * 2 + 1] : sample[index]) == key[index];
    const uint32_t alpha = isKey ? 0 : kind == 4 ? channel(1) : kind == 6 ? channel(3) : 255;
    return kind == 0 || kind == 4 ? alpha << 24 | channel(0) << 16 | channel(0) << 8 | channel(0) : alpha << 24 | channel(0) << 16 | channel(1) << 8 | channel(2);
  }

  uint16_t over(uint32_t red, uint32_t green, uint32_t blue, uint32_t alpha) const {
    const auto mixed = [alpha](uint32_t above, uint32_t below) { return (above * alpha + below * (255 - alpha)) / 255; };
    const uint32_t r = mixed(red, (background >> 11) * 255u / 31), g = mixed(green, (background >> 5 & 63) * 255u / 63), b = mixed(blue, (background & 31) * 255u / 31);
    return static_cast<uint16_t>((r & 0xF8) << 8 | (g & 0xFC) << 3 | b >> 3);
  }

  void place(const uint8_t* data) {
    const Pass& now = current();
    if (isInterlaced) {
      const int y = now.top + line * now.down;
      if (y % factor != 0 || y / factor >= image.height) return;
      uint16_t* const target = image.pixels.get() + static_cast<size_t>(y / factor) * image.width;
      for (int column = 0; column < columns; ++column) {
        const int x = now.left + column * now.across;
        if (x % factor != 0 || x / factor >= image.width) continue;
        const uint32_t pixel = pixelAt(data, column);
        target[x / factor] = over(pixel >> 16 & 255, pixel >> 8 & 255, pixel & 255, pixel >> 24);
      }
      return;
    }
    const int y = line / factor;
    if (y >= image.height) return;
    if (line % factor == 0) std::fill(sums.begin(), sums.end(), 0);
    for (int x = 0; x < image.width * factor; ++x) {
      const uint32_t pixel = pixelAt(data, x), alpha = pixel >> 24;
      uint32_t* const sum = &sums[static_cast<size_t>(x / factor) * 4];
      sum[0] += (pixel >> 16 & 255) * alpha;
      sum[1] += (pixel >> 8 & 255) * alpha;
      sum[2] += (pixel & 255) * alpha;
      sum[3] += alpha;
    }
    if (line % factor != factor - 1 && line != height - 1) return;
    uint16_t* const target = image.pixels.get() + static_cast<size_t>(y) * image.width;
    const auto count = static_cast<uint32_t>(factor * (line % factor + 1));
    for (int x = 0; x < image.width; ++x) {
      const uint32_t* const sum = &sums[static_cast<size_t>(x) * 4];
      target[x] = sum[3] == 0 ? background : over(sum[0] / sum[3], sum[1] / sum[3], sum[2] / sum[3], sum[3] / count);
    }
  }

  DecodedImage& image;
  const std::atomic<bool>& cancelled;
  uint16_t background;
  int width = 0, height = 0, bits = 8, kind = 0, channels = 1, factor = 1;
  bool isInterlaced = false, isDone = false, hasKey = false;
  int key[4] = {};
  std::array<uint32_t, 256> palette{};
  LargeVector<uint8_t> row, above;
  LargeVector<uint32_t> sums;
  size_t rowBytes = 0, filled = 0;
  int pass = 0, columns = 0, rows = 0, line = 0;
};

}  // namespace

ImageError decodeAnyPng(ByteSource& source, DecodedImage& image, const std::atomic<bool>& cancelled, size_t maximumPixels, uint16_t background) {
  if (!source.seek(8)) return ImageError::Damaged;
  const auto reader = std::make_unique<Reader>(image, cancelled, background);
  Inflater inflater;
  LargeVector<uint8_t> buffer(4096);
  bool hasHeader = false;
  for (;;) {
    uint8_t head[8];
    if (!source.readExactly(head, sizeof(head))) break;
    uint32_t left = readBig32(head);
    const uint32_t end = source.position() + left + 4;
    if (left > source.size()) break;
    const auto is = [&](const char* name) { return std::memcmp(head + 4, name, 4) == 0; };
    if (is("IHDR")) {
      if (left < 13 || !source.readExactly(buffer.data(), 13)) return ImageError::Damaged;
      const ImageError error = reader->begin(buffer.data(), maximumPixels);
      if (error != ImageError::None) return error;
      hasHeader = true;
    } else if ((is("PLTE") || is("tRNS")) && hasHeader && left <= 768) {
      if (!source.readExactly(buffer.data(), left)) return ImageError::Damaged;
      is("PLTE") ? reader->readPalette(buffer.data(), left) : reader->readTransparency(buffer.data(), left);
    } else if (is("IDAT")) {
      if (!hasHeader) return ImageError::Damaged;
      while (left > 0) {
        const size_t count = source.read(buffer.data(), std::min<size_t>(left, buffer.size()));
        if (count == 0) return reader->hasRows ? ImageError::None : ImageError::Damaged;
        left -= static_cast<uint32_t>(count);
        const bool goesOn = inflater.write(buffer.data(), count, [&](const uint8_t* data, size_t length) { return reader->write(data, length); });
        if (cancelled) return ImageError::Cancelled;
        if (!goesOn) return reader->hasRows ? ImageError::None : ImageError::Damaged;
      }
    } else if (is("IEND")) {
      break;
    }
    if (!source.seek(end)) break;
  }
  return reader->hasRows ? ImageError::None : ImageError::Damaged;
}

}  // namespace cyborg
