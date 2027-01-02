#include "PdfJbig2.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <map>
#include <memory>
#include <optional>

#include "../core/Rtos.h"
#include "PdfFilters.h"

namespace cyborg::pdf {

namespace {

constexpr size_t mostMemory = 5 * 1024 * 1024;
constexpr uint32_t mostSymbols = 65536, mostInstances = 2000000;
constexpr int longestSide = 65535;

// Thrown when the data makes no sense. Whatever has been drawn on the page until then stays.
struct Nonsense {};

void demand(bool condition) {
  if (!condition) throw Nonsense();
}

// ---- Bitmaps ----

// Does not own its pixels; they belong to the store.
struct Bitmap {
  int width = 0, height = 0, stride = 0;
  uint8_t* bits = nullptr;

  int get(int x, int y) const { return static_cast<unsigned>(x) < static_cast<unsigned>(width) && static_cast<unsigned>(y) < static_cast<unsigned>(height) ? bits[y * stride + (x >> 3)] >> (7 - (x & 7)) & 1 : 0; }
  void set(int x, int y) { bits[y * stride + (x >> 3)] |= static_cast<uint8_t>(0x80 >> (x & 7)); }
};

enum class Combine : uint8_t { Or, And, Xor, Xnor, Replace };

void draw(Bitmap& page, const Bitmap& picture, int left, int top, Combine how) {
  const int from = std::max(0, -top), to = std::min(picture.height, page.height - top);
  const int first = std::max(0, -left), last = std::min(picture.width, page.width - left);
  if (first >= last) return;
  for (int y = from; y < to; ++y) {
    uint8_t* row = page.bits + static_cast<size_t>(y + top) * static_cast<size_t>(page.stride);
    const uint8_t* source = picture.bits + static_cast<size_t>(y) * static_cast<size_t>(picture.stride);
    // Whole bytes of the page at a time.
    for (int x = first; x < last;) {
      const int target = x + left, offset = target & 7, count = std::min(8 - offset, last - x);
      const int byte = x >> 3, shift = x & 7;
      uint32_t value = static_cast<uint32_t>(source[byte]) << 8 | (byte + 1 < picture.stride ? source[byte + 1] : 0u);
      value = (value >> (8 - shift) & 0xFF) >> offset;
      const auto mask = static_cast<uint8_t>((0xFF >> offset) & (0xFF << (8 - offset - count)));
      uint8_t& below = row[target >> 3];
      const auto above = static_cast<uint8_t>(value);
      uint8_t result = 0;
      switch (how) {
        case Combine::Or:
          result = below | above;
          break;
        case Combine::And:
          result = below & above;
          break;
        case Combine::Xor:
          result = below ^ above;
          break;
        case Combine::Xnor:
          result = static_cast<uint8_t>(~(below ^ above));
          break;
        case Combine::Replace:
          result = above;
          break;
      }
      below = static_cast<uint8_t>((below & ~mask) | (result & mask));
      x += count;
    }
  }
}

class Store {
 public:
  Bitmap make(int width, int height, bool isBlack = false) {
    demand(width >= 0 && height >= 0 && width <= longestSide && height <= longestSide);
    Bitmap bitmap;
    bitmap.width = width;
    bitmap.height = height;
    bitmap.stride = (width + 7) / 8;
    const size_t bytes = static_cast<size_t>(bitmap.stride) * static_cast<size_t>(height);
    bitmap.bits = take(bytes);
    std::memset(bitmap.bits, isBlack ? 0xFF : 0, bytes);
    return bitmap;
  }
  // What is made after a mark can be given back all at once.
  struct Mark {
    size_t chunks, used, total;
  };
  Mark mark() const { return {chunks.size(), used, total}; }
  void release(const Mark& to) {
    chunks.resize(to.chunks);
    sizes.resize(to.chunks);
    used = to.used;
    total = to.total;
  }

 private:
  static constexpr size_t chunkBytes = 32 * 1024;
  uint8_t* take(size_t bytes) {
    bytes = std::max<size_t>(8, (bytes + 7) / 8 * 8);
    if (chunks.empty() || used + bytes > sizes.back()) {
      const size_t size = std::max(chunkBytes, bytes);
      if (total + size > mostMemory) throw std::bad_alloc();
      HeapArray<uint8_t> chunk = allocateLarge<uint8_t>(size);
      if (!chunk) throw std::bad_alloc();
      chunks.push_back(std::move(chunk));
      sizes.push_back(size);
      total += size;
      used = 0;
    }
    uint8_t* place = chunks.back().get() + used;
    used += bytes;
    return place;
  }

  std::vector<HeapArray<uint8_t>> chunks;
  std::vector<size_t> sizes;
  size_t used = 0, total = 0;
};

// ---- Arithmetic coding ----

struct Probability {
  uint16_t size;
  uint8_t more, less;
  bool isSwitched;
};
constexpr Probability probabilities[47] = {
    {0x5601, 1, 1, true},   {0x3401, 2, 6, false},  {0x1801, 3, 9, false},  {0x0AC1, 4, 12, false}, {0x0521, 5, 29, false}, {0x0221, 38, 33, false}, {0x5601, 7, 6, true},   {0x5401, 8, 14, false},
    {0x4801, 9, 14, false}, {0x3801, 10, 14, false}, {0x3001, 11, 17, false}, {0x2401, 12, 18, false}, {0x1C01, 13, 20, false}, {0x1601, 29, 21, false}, {0x5601, 15, 14, true},  {0x5401, 16, 14, false},
    {0x5101, 17, 15, false}, {0x4801, 18, 16, false}, {0x3801, 19, 17, false}, {0x3401, 20, 18, false}, {0x3001, 21, 19, false}, {0x2801, 22, 19, false}, {0x2401, 23, 20, false}, {0x2201, 24, 21, false},
    {0x1C01, 25, 22, false}, {0x1801, 26, 23, false}, {0x1601, 27, 24, false}, {0x1401, 28, 25, false}, {0x1201, 29, 26, false}, {0x1101, 30, 27, false}, {0x0AC1, 31, 28, false}, {0x09C1, 32, 29, false},
    {0x08A1, 33, 30, false}, {0x0521, 34, 31, false}, {0x0441, 35, 32, false}, {0x02A1, 36, 33, false}, {0x0221, 37, 34, false}, {0x0141, 38, 35, false}, {0x0111, 39, 36, false}, {0x0085, 40, 37, false},
    {0x0049, 41, 38, false}, {0x0025, 42, 39, false}, {0x0015, 43, 40, false}, {0x0009, 44, 41, false}, {0x0005, 45, 42, false}, {0x0001, 45, 43, false}, {0x5601, 46, 46, false}};

// Each context is one byte: the state, and in the lowest bit the more likely value.
using Contexts = LargeVector<uint8_t>;

class ArithmeticDecoder {
 public:
  ArithmeticDecoder(const uint8_t* from, size_t length) : data(from), size(length) {
    code = static_cast<uint32_t>(byteAt(0) ^ 0xFF) << 16;
    readByte();
    code <<= 7;
    left -= 7;
    interval = 0x8000;
  }

  int bit(uint8_t& context) {
    const Probability& state = probabilities[context >> 1];
    int value = context & 1;
    interval -= state.size;
    if ((code >> 16) < interval) {
      if (interval & 0x8000) return value;
      if (interval < state.size) {
        value ^= 1;
        context = static_cast<uint8_t>(state.less << 1 | ((context & 1) ^ (state.isSwitched ? 1 : 0)));
      } else {
        context = static_cast<uint8_t>(state.more << 1 | (context & 1));
      }
    } else {
      code -= interval << 16;
      if (interval < state.size) {
        context = static_cast<uint8_t>(state.more << 1 | (context & 1));
      } else {
        value ^= 1;
        context = static_cast<uint8_t>(state.less << 1 | ((context & 1) ^ (state.isSwitched ? 1 : 0)));
      }
      interval = state.size;
    }
    do {
      if (left == 0) readByte();
      interval <<= 1;
      code <<= 1;
      --left;
    } while (!(interval & 0x8000));
    return value;
  }
  bool isPastEnd() const { return at > size + 1024; }

 private:
  int byteAt(size_t index) const { return index < size ? data[index] : 0xFF; }
  // The code is kept upside down, as in the software conventions of the standard.
  void readByte() {
    if (byteAt(at) == 0xFF) {
      if (byteAt(at + 1) > 0x8F) {
        left = 8;
        if (at >= size) ++at;
      } else {
        ++at;
        code += 0xFE00 - (static_cast<uint32_t>(byteAt(at)) << 9);
        left = 7;
      }
    } else {
      ++at;
      code += 0xFF00 - (static_cast<uint32_t>(byteAt(at)) << 8);
      left = 8;
    }
  }

  const uint8_t* data;
  size_t size;
  size_t at = 0;
  uint32_t code = 0, interval = 0;
  int left = 0;
};

// Whole numbers; none means "out of band", the end of a list.
struct NumberDecoder {
  Contexts contexts = Contexts(512, 0);

  std::optional<int> read(ArithmeticDecoder& decoder) {
    uint32_t before = 1;
    const auto bit = [&] {
      const int value = decoder.bit(contexts[before]);
      before = before < 256 ? before << 1 | static_cast<uint32_t>(value) : ((before << 1 | static_cast<uint32_t>(value)) & 511) | 256;
      return value;
    };
    const auto bits = [&](int count) {
      uint32_t value = 0;
      while (count-- > 0) value = value << 1 | static_cast<uint32_t>(bit());
      return value;
    };
    const int sign = bit();
    uint32_t value;
    if (!bit()) value = bits(2);
    else if (!bit()) value = bits(4) + 4;
    else if (!bit()) value = bits(6) + 20;
    else if (!bit()) value = bits(8) + 84;
    else if (!bit()) value = bits(12) + 340;
    else value = bits(32) + 4436;
    if (sign && value == 0) return std::nullopt;
    demand(value < 0x40000000);
    return sign ? -static_cast<int>(value) : static_cast<int>(value);
  }
};

// ---- Huffman coding ----

class BitReader {
 public:
  BitReader(const uint8_t* from, size_t length) : data(from), size(length) {}
  int bit() {
    demand(at / 8 < size);
    const int value = data[at / 8] >> (7 - at % 8) & 1;
    ++at;
    return value;
  }
  uint32_t bits(int count) {
    uint32_t value = 0;
    while (count-- > 0) value = value << 1 | static_cast<uint32_t>(bit());
    return value;
  }
  void align() { at = (at + 7) / 8 * 8; }
  size_t position() const { return at / 8; }
  void skip(size_t bytes) { at += bytes * 8; }
  const uint8_t* rest() const { return data + std::min(position(), size); }
  size_t left() const { return size - std::min(position(), size); }

 private:
  const uint8_t* data;
  size_t size, at = 0;
};

struct HuffmanLine {
  int low;
  uint8_t length, extra;   // Of the code, and of the bits that follow it.
  char kind = 0;           // 'l' for everything below low, 'o' for out of band.
};

class HuffmanTable {
 public:
  HuffmanTable() = default;
  explicit HuffmanTable(std::vector<HuffmanLine> from) : lines(std::move(from)), codes(lines.size()) {
    uint32_t code = 0;
    for (int length = 1; length <= 32; ++length) {
      code <<= 1;
      for (size_t index = 0; index < lines.size(); ++index) {
        if (lines[index].length == length) codes[index] = code++;
      }
    }
  }

  std::optional<int> read(BitReader& reader) const {
    uint32_t code = 0;
    for (int length = 1; length <= 32; ++length) {
      code = code << 1 | static_cast<uint32_t>(reader.bit());
      for (size_t index = 0; index < lines.size(); ++index) {
        const HuffmanLine& line = lines[index];
        if (line.length != length || codes[index] != code) continue;
        if (line.kind == 'o') return std::nullopt;
        const auto extra = static_cast<int>(reader.bits(line.extra));
        return line.kind == 'l' ? line.low - extra : line.low + extra;
      }
    }
    throw Nonsense();
  }

 private:
  std::vector<HuffmanLine> lines;
  std::vector<uint32_t> codes;
};

// The fifteen tables that need not be sent along.
const HuffmanTable& standardTable(int number) {
  static const HuffmanTable tables[15] = {
      HuffmanTable({{0, 1, 4}, {16, 2, 8}, {272, 3, 16}, {65808, 3, 32}}),
      HuffmanTable({{0, 1, 0}, {1, 2, 0}, {2, 3, 0}, {3, 4, 3}, {11, 5, 6}, {75, 6, 32}, {0, 6, 0, 'o'}}),
      HuffmanTable({{-256, 8, 8}, {0, 1, 0}, {1, 2, 0}, {2, 3, 0}, {3, 4, 3}, {11, 5, 6}, {-257, 8, 32, 'l'}, {75, 7, 32}, {0, 6, 0, 'o'}}),
      HuffmanTable({{1, 1, 0}, {2, 2, 0}, {3, 3, 0}, {4, 4, 3}, {12, 5, 6}, {76, 5, 32}}),
      HuffmanTable({{-255, 7, 8}, {1, 1, 0}, {2, 2, 0}, {3, 3, 0}, {4, 4, 3}, {12, 5, 6}, {-256, 7, 32, 'l'}, {76, 6, 32}}),
      HuffmanTable({{-2048, 5, 10}, {-1024, 4, 9}, {-512, 4, 8}, {-256, 4, 7}, {-128, 5, 6}, {-64, 5, 5}, {-32, 4, 5}, {0, 2, 7}, {128, 3, 7}, {256, 3, 8}, {512, 4, 9}, {1024, 4, 10}, {-2049, 6, 32, 'l'}, {2048, 6, 32}}),
      HuffmanTable({{-1024, 4, 9}, {-512, 3, 8}, {-256, 4, 7}, {-128, 5, 6}, {-64, 5, 5}, {-32, 4, 5}, {0, 4, 5}, {32, 5, 5}, {64, 5, 6}, {128, 4, 7}, {256, 3, 8}, {512, 3, 9}, {1024, 3, 10}, {-1025, 5, 32, 'l'}, {2048, 5, 32}}),
      HuffmanTable({{-15, 8, 3}, {-7, 9, 1}, {-5, 8, 1}, {-3, 9, 0}, {-2, 7, 0}, {-1, 4, 0}, {0, 2, 1}, {2, 5, 0}, {3, 6, 0}, {4, 3, 4}, {20, 6, 1}, {22, 4, 4}, {38, 4, 5}, {70, 5, 6}, {134, 5, 7}, {262, 6, 7}, {390, 7, 8}, {646, 6, 10}, {-16, 9, 32, 'l'}, {1670, 9, 32}, {0, 2, 0, 'o'}}),
      HuffmanTable({{-31, 8, 4}, {-15, 9, 2}, {-11, 8, 2}, {-7, 9, 1}, {-5, 7, 1}, {-3, 4, 1}, {-1, 3, 1}, {1, 3, 1}, {3, 5, 1}, {5, 6, 1}, {7, 3, 5}, {39, 6, 2}, {43, 4, 5}, {75, 4, 6}, {139, 5, 7}, {267, 5, 8}, {523, 6, 8}, {779, 7, 9}, {1291, 6, 11}, {-32, 9, 32, 'l'}, {3339, 9, 32}, {0, 2, 0, 'o'}}),
      HuffmanTable({{-21, 7, 4}, {-5, 8, 0}, {-4, 7, 0}, {-3, 5, 0}, {-2, 2, 2}, {2, 5, 0}, {3, 6, 0}, {4, 7, 0}, {5, 8, 0}, {6, 2, 6}, {70, 5, 5}, {102, 6, 5}, {134, 6, 6}, {198, 6, 7}, {326, 6, 8}, {582, 6, 9}, {1094, 6, 10}, {2118, 7, 11}, {-22, 8, 32, 'l'}, {4166, 8, 32}, {0, 2, 0, 'o'}}),
      HuffmanTable({{1, 1, 0}, {2, 2, 1}, {4, 4, 0}, {5, 4, 1}, {7, 5, 1}, {9, 5, 2}, {13, 6, 2}, {17, 7, 2}, {21, 7, 3}, {29, 7, 4}, {45, 7, 5}, {77, 7, 6}, {141, 7, 32}}),
      HuffmanTable({{1, 1, 0}, {2, 2, 0}, {3, 3, 1}, {5, 5, 0}, {6, 5, 1}, {8, 6, 1}, {10, 7, 0}, {11, 7, 1}, {13, 7, 2}, {17, 7, 3}, {25, 7, 4}, {41, 8, 5}, {73, 8, 32}}),
      HuffmanTable({{1, 1, 0}, {2, 3, 0}, {3, 4, 0}, {4, 5, 0}, {5, 4, 1}, {7, 3, 3}, {15, 6, 1}, {17, 6, 2}, {21, 6, 3}, {29, 6, 4}, {45, 6, 5}, {77, 7, 6}, {141, 7, 32}}),
      HuffmanTable({{-2, 3, 0}, {-1, 3, 0}, {0, 1, 0}, {1, 3, 0}, {2, 3, 0}}),
      HuffmanTable({{-24, 7, 4}, {-8, 6, 2}, {-4, 5, 1}, {-2, 4, 0}, {-1, 3, 0}, {0, 1, 0}, {1, 3, 0}, {2, 4, 0}, {3, 5, 1}, {5, 6, 2}, {9, 7, 4}, {-25, 7, 32, 'l'}, {25, 7, 32}}),
  };
  return tables[number - 1];
}

// ---- Regions ----

using Offsets = std::array<int8_t, 8>;  // Where the adaptive pixels are: x and y of each.

struct Skip {
  const Bitmap* bitmap = nullptr;
};

void readGeneric(ArithmeticDecoder& decoder, Contexts& contexts, Bitmap& bitmap, int kind, bool isTypical, const Offsets& at, const Skip& skip, const std::atomic<bool>& cancelled) {
  static constexpr uint32_t typicalContexts[4] = {0x9B25, 0x0795, 0x00E5, 0x0195};
  static constexpr Offsets usual[4] = {{3, -1, -3, -1, 2, -2, -2, -2}, {3, -1}, {2, -1}, {2, -1}};
  const size_t adaptive = kind == 0 ? 8 : 2;
  const bool isUsual = std::equal(at.begin(), at.begin() + adaptive, usual[kind].begin());
  bool isRepeated = false;
  for (int y = 0; y < bitmap.height; ++y) {
    if (y % 32 == 0) breathe();
    if (cancelled || decoder.isPastEnd()) return;
    if (isTypical) {
      isRepeated ^= decoder.bit(contexts[typicalContexts[kind]]) != 0;
      if (isRepeated) {
        if (y > 0) std::memcpy(bitmap.bits + y * bitmap.stride, bitmap.bits + (y - 1) * bitmap.stride, static_cast<size_t>(bitmap.stride));
        continue;
      }
    }
    // Windows over the two rows above and what has been read of this one slide along.
    uint32_t above2 = 0, above1 = 0, here = 0;
    const auto next2 = [&](int x) { return static_cast<uint32_t>(bitmap.get(x, y - 2)); };
    const auto next1 = [&](int x) { return static_cast<uint32_t>(bitmap.get(x, y - 1)); };
    for (int x = 0; x < 3; ++x) {
      above2 = above2 << 1 | next2(x);
      above1 = above1 << 1 | next1(x);
    }
    // above1 has the pixels up to x + 3 in its lowest bits, above2 those up to x + 2 after the shift below.
    above1 = above1 << 1 | next1(3);
    for (int x = 0; x < bitmap.width; ++x) {
      if (!(skip.bitmap && skip.bitmap->get(x, y))) {
        uint32_t context = 0;
        switch (kind) {
          case 0:
            context = (here & 0xF) | (above1 & 0x7F) << 4 | (above2 & 0x1F) << 11;
            if (!isUsual) context = (context & 0x73EF) | static_cast<uint32_t>(bitmap.get(x + at[0], y + at[1])) << 4 | static_cast<uint32_t>(bitmap.get(x + at[2], y + at[3])) << 10 | static_cast<uint32_t>(bitmap.get(x + at[4], y + at[5])) << 11 | static_cast<uint32_t>(bitmap.get(x + at[6], y + at[7])) << 15;
            break;
          case 1:
            context = (here & 7) | (above1 & 0x3F) << 3 | (above2 & 0xF) << 9;
            if (!isUsual) context = (context & 0x1FF7) | static_cast<uint32_t>(bitmap.get(x + at[0], y + at[1])) << 3;
            break;
          case 2:
            context = (here & 3) | (above1 >> 1 & 0x1F) << 2 | (above2 >> 1 & 7) << 7;
            if (!isUsual) context = (context & 0x3FB) | static_cast<uint32_t>(bitmap.get(x + at[0], y + at[1])) << 2;
            break;
          default:
            context = (here & 0xF) | (above1 >> 1 & 0x3F) << 4;
            if (!isUsual) context = (context & 0x3EF) | static_cast<uint32_t>(bitmap.get(x + at[0], y + at[1])) << 4;
        }
        const int value = decoder.bit(contexts[context]);
        if (value) bitmap.set(x, y);
        here = here << 1 | static_cast<uint32_t>(value);
      } else {
        here <<= 1;
      }
      above2 = above2 << 1 | next2(x + 3);
      above1 = above1 << 1 | next1(x + 4);
    }
  }
}

void readRefinement(ArithmeticDecoder& decoder, Contexts& contexts, Bitmap& bitmap, int kind, bool isTypical, const Bitmap& reference, int dx, int dy, const Offsets& at, const std::atomic<bool>& cancelled) {
  bool isPredicted = false;
  for (int y = 0; y < bitmap.height; ++y) {
    if (y % 32 == 0) breathe();
    if (cancelled || decoder.isPastEnd()) return;
    if (isTypical) isPredicted ^= decoder.bit(contexts[kind == 0 ? 0x100 : 0x080]) != 0;
    for (int x = 0; x < bitmap.width; ++x) {
      const int rx = x - dx, ry = y - dy;
      const auto old = [&](int atX, int atY) { return static_cast<uint32_t>(reference.get(rx + atX, ry + atY)); };
      const auto made = [&](int atX, int atY) { return static_cast<uint32_t>(bitmap.get(x + atX, y + atY)); };
      if (isPredicted) {
        const uint32_t middle = old(0, 0);
        if (old(-1, -1) == middle && old(0, -1) == middle && old(1, -1) == middle && old(-1, 0) == middle && old(1, 0) == middle && old(-1, 1) == middle && old(0, 1) == middle && old(1, 1) == middle) {
          if (middle) bitmap.set(x, y);
          continue;
        }
      }
      uint32_t context;
      if (kind == 0) {
        context = made(-1, 0) | made(1, -1) << 1 | made(0, -1) << 2 | made(at[0], at[1]) << 3 | old(1, 1) << 4 | old(0, 1) << 5 | old(-1, 1) << 6 | old(1, 0) << 7 | old(0, 0) << 8 | old(-1, 0) << 9 | old(1, -1) << 10 | old(0, -1) << 11 | old(at[2], at[3]) << 12;
      } else {
        context = made(-1, 0) | made(1, -1) << 1 | made(0, -1) << 2 | made(-1, -1) << 3 | old(1, 1) << 4 | old(0, 1) << 5 | old(1, 0) << 6 | old(0, 0) << 7 | old(-1, 0) << 8 | old(0, -1) << 9;
      }
      if (decoder.bit(contexts[context])) bitmap.set(x, y);
    }
  }
}

// Returns how many bytes it took.
size_t readFax(const uint8_t* data, size_t length, Bitmap& bitmap) {
  FaxOptions options;
  options.k = -1;
  options.columns = bitmap.width;
  options.rows = bitmap.height;
  options.isBlackOne = true;
  int y = 0;
  size_t used = 0;
  if (bitmap.width > 0 && bitmap.height > 0) {
    decodeFax(data, length, options, [&](const uint8_t* row) {
      if (y < bitmap.height) std::memcpy(bitmap.bits + y * bitmap.stride, row, static_cast<size_t>(bitmap.stride));
      return ++y < bitmap.height;
    }, &used);
  }
  return used;
}

struct SymbolDictionary {
  LargeVector<Bitmap> symbols;
  Contexts generic, refinement;  // Kept for a dictionary that goes on from here.
};

struct Segment {
  uint32_t number = 0, page = 0;
  int type = 0;
  std::vector<uint32_t> references;
  const uint8_t* data = nullptr;
  size_t length = 0;
  bool isEndless = false;
};

struct ByteReader {
  const uint8_t* data;
  size_t size, at = 0;
  uint32_t number(int bytes) {
    demand(at + static_cast<size_t>(bytes) <= size);
    uint32_t value = 0;
    while (bytes-- > 0) value = value << 8 | data[at++];
    return value;
  }
  void readOffsets(Offsets& into, size_t count) {
    for (size_t index = 0; index < count; ++index) into[index] = static_cast<int8_t>(number(1));
  }
};

struct RegionInfo {
  int width, height, x, y;
  Combine combine;
};

int bitsFor(uint32_t count) {
  int bits = 0;
  while (bits < 31 && (1u << bits) < count) ++bits;
  return bits;
}

class Decoder {
 public:
  Decoder(int width, int height, const std::atomic<bool>& stop) : pageWidth(width), pageHeight(height), cancelled(stop) {}

  void read(const Bytes& bytes) {
    ByteReader reader{bytes.data(), bytes.size()};
    static constexpr uint8_t signature[8] = {0x97, 'J', 'B', '2', 0x0D, 0x0A, 0x1A, 0x0A};
    bool isScattered = false;
    if (bytes.size() > 13 && std::equal(std::begin(signature), std::end(signature), bytes.begin())) {  // A whole file, which should not be here.
      reader.at = 8;
      const uint32_t flags = reader.number(1);
      if (!(flags & 2)) reader.number(4);
      isScattered = !(flags & 1);
    }
    std::vector<Segment> segments;
    while (reader.at + 11 <= reader.size && segments.size() < 20000) {
      Segment segment = readHeader(reader);
      const bool isLast = segment.type == 51;
      if (!isScattered) {
        placeData(segment, reader);
        try {
          handle(segment);
        } catch (const Nonsense&) {
          hasDamage = true;
        }
        if (cancelled) return;
      } else {
        segments.push_back(std::move(segment));
      }
      if (isLast) break;
    }
    for (Segment& segment : segments) {
      placeData(segment, reader);
      try {
        handle(segment);
      } catch (const Nonsense&) {
        hasDamage = true;
      }
      if (cancelled) return;
    }
  }

  Bitmap page;
  bool hasPage = false, hasDamage = false;

 private:
  static Segment readHeader(ByteReader& reader) {
    Segment segment;
    segment.number = reader.number(4);
    const uint32_t flags = reader.number(1);
    segment.type = static_cast<int>(flags & 63);
    uint32_t count = reader.number(1);
    if (count >> 5 == 7) {
      --reader.at;
      count = reader.number(4) & 0x1FFFFFFF;
      reader.at += (count + 8) / 8;
    } else {
      count >>= 5;
    }
    demand(count < 20000);
    const int bytes = segment.number <= 256 ? 1 : segment.number <= 65536 ? 2 : 4;
    for (uint32_t index = 0; index < count; ++index) segment.references.push_back(reader.number(bytes));
    segment.page = reader.number(flags & 64 ? 4 : 1);
    const uint32_t length = reader.number(4);
    segment.isEndless = length == 0xFFFFFFFF;
    segment.length = length;
    return segment;
  }

  static void placeData(Segment& segment, ByteReader& reader) {
    segment.data = reader.data + std::min(reader.at, reader.size);
    const size_t rest = reader.size - std::min(reader.at, reader.size);
    if (segment.isEndless) {
      // Only generic regions may leave it open. They end with a mark, and the number of rows follows.
      const bool isFax = rest > 17 && (segment.data[17] & 1);
      size_t end = 18;
      while (end + 2 <= rest && !(isFax ? segment.data[end] == 0 && segment.data[end + 1] == 0 : segment.data[end] == 0xFF && segment.data[end + 1] == 0xAC)) ++end;
      segment.length = std::min(rest, end + 6);
    }
    segment.length = std::min(segment.length, rest);
    reader.at += segment.length;
  }

  void handle(const Segment& segment) {
    ByteReader reader{segment.data, segment.length};
    switch (segment.type) {
      case 0:
        return readSymbols(segment, reader);
      case 4:
      case 6:
      case 7:
        return finish(segment, reader, [&](const RegionInfo& region) { return readText(segment, reader, region); });
      case 16:
        return readPatterns(segment, reader);
      case 20:
      case 22:
      case 23:
        return finish(segment, reader, [&](const RegionInfo& region) { return readHalftone(segment, reader, region); });
      case 36:
      case 38:
      case 39:
        return finish(segment, reader, [&](const RegionInfo& region) { return readGenericRegion(segment, reader, region); });
      case 40:
      case 42:
      case 43:
        return finish(segment, reader, [&](const RegionInfo& region) { return readRefinementRegion(segment, reader, region); });
      case 48: {
        if (hasPage) return;
        const uint32_t width = reader.number(4), height = reader.number(4);
        reader.at += 8;
        const uint32_t flags = reader.number(1);
        // The page is as large as the PDF says, unless its picture knows better.
        page = store.make(static_cast<int>(std::min<uint32_t>(width, longestSide)), height == 0xFFFFFFFF ? pageHeight : static_cast<int>(std::min<uint32_t>(height, longestSide)), (flags & 4) != 0);
        hasPage = true;
        return;
      }
      case 53:
        return readTable(segment, reader);
      default:
        return;
    }
  }

  static RegionInfo readRegion(ByteReader& reader) {
    RegionInfo region{};
    region.width = static_cast<int>(reader.number(4));
    region.height = static_cast<int>(reader.number(4));
    region.x = static_cast<int>(reader.number(4));
    region.y = static_cast<int>(reader.number(4));
    region.combine = static_cast<Combine>(std::min<uint32_t>(reader.number(1) & 7, 4));
    demand(region.width >= 0 && region.height >= 0 && region.width <= longestSide && region.height <= longestSide);
    return region;
  }

  // Regions go onto the page at once or are kept for a later refinement.
  template <typename Make>
  void finish(const Segment& segment, ByteReader& reader, const Make& make) {
    RegionInfo region = readRegion(reader);
    if (segment.isEndless && segment.length > 22) {
      ByteReader end{segment.data + segment.length - 4, 4};
      region.height = static_cast<int>(std::min<uint32_t>(end.number(4), static_cast<uint32_t>(region.height)));
    }
    const bool isKept = segment.type == 4 || segment.type == 20 || segment.type == 36 || segment.type == 40;
    if (!hasPage && !isKept) {
      page = store.make(pageWidth, pageHeight);
      hasPage = true;
    }
    const Store::Mark before = store.mark();
    const Bitmap result = make(region);
    if (isKept) {
      regions[segment.number] = result;
      return;
    }
    draw(page, result, region.x, region.y, region.combine);
    store.release(before);
  }

  Bitmap readGenericRegion(const Segment&, ByteReader& reader, const RegionInfo& region) {
    const uint32_t flags = reader.number(1);
    const int kind = static_cast<int>(flags >> 1 & 3);
    Bitmap bitmap = store.make(region.width, region.height);
    if (flags & 1) {
      readFax(reader.data + reader.at, reader.size - reader.at, bitmap);
      return bitmap;
    }
    Offsets at{};
    reader.readOffsets(at, kind == 0 ? 8 : 2);
    Contexts contexts(65536, 0);
    ArithmeticDecoder decoder(reader.data + reader.at, reader.size - reader.at);
    readGeneric(decoder, contexts, bitmap, kind, (flags & 8) != 0, at, {}, cancelled);
    return bitmap;
  }

  Bitmap readRefinementRegion(const Segment& segment, ByteReader& reader, const RegionInfo& region) {
    const uint32_t flags = reader.number(1);
    const int kind = static_cast<int>(flags & 1);
    Offsets at{};
    if (kind == 0) reader.readOffsets(at, 4);
    Bitmap bitmap = store.make(region.width, region.height);
    const Bitmap* reference = nullptr;
    for (const uint32_t number : segment.references) {
      if (const auto known = regions.find(number); known != regions.end()) reference = &known->second;
    }
    Contexts contexts(8192, 0);
    ArithmeticDecoder decoder(reader.data + reader.at, reader.size - reader.at);
    // Without a region of its own it improves what is already on the page.
    if (reference) readRefinement(decoder, contexts, bitmap, kind, (flags & 2) != 0, *reference, 0, 0, at, cancelled);
    else readRefinement(decoder, contexts, bitmap, kind, (flags & 2) != 0, page, -region.x, -region.y, at, cancelled);
    return bitmap;
  }

  // ---- Symbols and text ----

  struct TextSettings {
    bool isHuffman = false, isRefined = false, isTransposed = false, isBlack = false;
    int stripBits = 0, corner = 0, offset = 0, refinementKind = 0;
    Combine combine = Combine::Or;
    uint32_t instances = 0;
    const HuffmanTable *first = nullptr, *next = nullptr, *down = nullptr, *moreWidth = nullptr, *moreHeight = nullptr, *moveX = nullptr, *moveY = nullptr, *bytes = nullptr;
    const HuffmanTable* symbolCodes = nullptr;
    int symbolBits = 0;
    Offsets at{};
  };
  struct TextNumbers {
    NumberDecoder down, first, next, inStrip, isRefined, moreWidth, moreHeight, moveX, moveY;
    Contexts symbols;
  };

  static uint32_t readSymbolNumber(ArithmeticDecoder& decoder, Contexts& contexts, int bits) {
    uint32_t before = 1;
    for (int index = 0; index < bits; ++index) before = before << 1 | static_cast<uint32_t>(decoder.bit(contexts[before]));
    return before - (1u << bits);
  }
  static int needed(const std::optional<int>& value) {
    demand(value.has_value());
    return *value;
  }

  void readInstances(const TextSettings& settings, Bitmap& bitmap, const LargeVector<Bitmap>& symbols, ArithmeticDecoder* decoder, BitReader* reader, TextNumbers* numbers, Contexts& refinement) {
    demand(settings.instances <= mostInstances && (settings.isHuffman ? reader != nullptr : decoder != nullptr && numbers != nullptr));
    const int strips = 1 << settings.stripBits;
    int strip = -needed(settings.isHuffman ? settings.down->read(*reader) : numbers->down.read(*decoder)) * strips;
    int firstPlace = 0;
    for (uint32_t done = 0; done < settings.instances;) {
      breathe();
      if (cancelled || (decoder && decoder->isPastEnd())) return;
      strip += needed(settings.isHuffman ? settings.down->read(*reader) : numbers->down.read(*decoder)) * strips;
      firstPlace += needed(settings.isHuffman ? settings.first->read(*reader) : numbers->first.read(*decoder));
      int place = firstPlace;
      for (bool isFirst = true;; isFirst = false) {
        if (!isFirst) {
          const std::optional<int> step = settings.isHuffman ? settings.next->read(*reader) : numbers->next.read(*decoder);
          if (!step) break;
          place += *step + settings.offset;
        }
        demand(done < settings.instances && std::abs(place) < 10000000 && std::abs(strip) < 10000000);
        const int inStrip = strips == 1 ? 0 : settings.isHuffman ? static_cast<int>(reader->bits(settings.stripBits)) : needed(numbers->inStrip.read(*decoder));
        const int across = strip + inStrip;
        const uint32_t number = settings.isHuffman ? static_cast<uint32_t>(settings.symbolCodes ? needed(settings.symbolCodes->read(*reader)) : static_cast<int>(reader->bits(settings.symbolBits))) : readSymbolNumber(*decoder, numbers->symbols, settings.symbolBits);
        demand(number < symbols.size());
        Bitmap shape = symbols[number];
        const Store::Mark before = store.mark();
        if (settings.isRefined && (settings.isHuffman ? reader->bit() : needed(numbers->isRefined.read(*decoder)))) {
          int moreWidth, moreHeight, moveX, moveY;
          if (settings.isHuffman) {
            moreWidth = needed(settings.moreWidth->read(*reader));
            moreHeight = needed(settings.moreHeight->read(*reader));
            moveX = needed(settings.moveX->read(*reader));
            moveY = needed(settings.moveY->read(*reader));
            const int bytes = needed(settings.bytes->read(*reader));
            reader->align();
            Bitmap refined = store.make(shape.width + moreWidth, shape.height + moreHeight);
            ArithmeticDecoder own(reader->rest(), bytes > 0 ? std::min<size_t>(static_cast<size_t>(bytes), reader->left()) : reader->left());
            readRefinement(own, refinement, refined, settings.refinementKind, false, shape, (moreWidth >> 1) + moveX, (moreHeight >> 1) + moveY, settings.at, cancelled);
            reader->skip(static_cast<size_t>(std::max(0, bytes)));
            shape = refined;
          } else {
            moreWidth = needed(numbers->moreWidth.read(*decoder));
            moreHeight = needed(numbers->moreHeight.read(*decoder));
            moveX = needed(numbers->moveX.read(*decoder));
            moveY = needed(numbers->moveY.read(*decoder));
            Bitmap refined = store.make(shape.width + moreWidth, shape.height + moreHeight);
            readRefinement(*decoder, refinement, refined, settings.refinementKind, false, shape, (moreWidth >> 1) + moveX, (moreHeight >> 1) + moveY, settings.at, cancelled);
            shape = refined;
          }
        }
        // Corners: 0 bottom left, 1 top left, 2 bottom right, 3 top right.
        const bool isRight = settings.corner >= 2, isBottom = settings.corner % 2 == 0;
        if (!settings.isTransposed && isRight) place += shape.width - 1;
        if (settings.isTransposed && isBottom) place += shape.height - 1;
        int left = settings.isTransposed ? across : place, top = settings.isTransposed ? place : across;
        if (isRight) left -= shape.width - 1;
        if (isBottom) top -= shape.height - 1;
        draw(bitmap, shape, left, top, settings.combine);
        if (!settings.isTransposed && !isRight) place += shape.width - 1;
        if (settings.isTransposed && !isBottom) place += shape.height - 1;
        store.release(before);
        ++done;
      }
    }
  }

  const HuffmanTable* chosenTable(const Segment& segment, size_t& own, uint32_t choice, std::initializer_list<int> standard) {
    if (choice < standard.size()) {
      const int number = *(standard.begin() + choice);
      if (number > 0) return &standardTable(number);
    }
    // One that comes with the file. They are used in the order in which they are named.
    size_t index = 0;
    for (const uint32_t number : segment.references) {
      const auto known = tables.find(number);
      if (known != tables.end() && index++ == own) {
        ++own;
        return &known->second;
      }
    }
    throw Nonsense();
  }

  LargeVector<Bitmap> symbolsFor(const Segment& segment) const {
    LargeVector<Bitmap> symbols;
    for (const uint32_t number : segment.references) {
      const auto known = dictionaries.find(number);
      if (known != dictionaries.end()) symbols.insert(symbols.end(), known->second.symbols.begin(), known->second.symbols.end());
    }
    return symbols;
  }

  Bitmap readText(const Segment& segment, ByteReader& reader, const RegionInfo& region) {
    const uint32_t flags = reader.number(2);
    TextSettings settings;
    settings.isHuffman = flags & 1;
    settings.isRefined = flags & 2;
    settings.stripBits = static_cast<int>(flags >> 2 & 3);
    settings.corner = static_cast<int>(flags >> 4 & 3);
    settings.isTransposed = flags & 64;
    settings.combine = static_cast<Combine>(flags >> 7 & 3);
    settings.isBlack = flags & 512;
    settings.offset = static_cast<int>(flags >> 10 & 31);
    if (settings.offset > 15) settings.offset -= 32;
    settings.refinementKind = static_cast<int>(flags >> 15 & 1);
    if (settings.isHuffman) {
      const uint32_t choices = reader.number(2);
      size_t own = 0;
      settings.first = chosenTable(segment, own, choices & 3, {6, 7});
      settings.next = chosenTable(segment, own, choices >> 2 & 3, {8, 9, 10});
      settings.down = chosenTable(segment, own, choices >> 4 & 3, {11, 12, 13});
      settings.moreWidth = chosenTable(segment, own, choices >> 6 & 3, {14, 15});
      settings.moreHeight = chosenTable(segment, own, choices >> 8 & 3, {14, 15});
      settings.moveX = chosenTable(segment, own, choices >> 10 & 3, {14, 15});
      settings.moveY = chosenTable(segment, own, choices >> 12 & 3, {14, 15});
      settings.bytes = chosenTable(segment, own, choices >> 14 & 1, {1});
    }
    if (settings.isRefined && settings.refinementKind == 0) reader.readOffsets(settings.at, 4);
    settings.instances = reader.number(4);
    const LargeVector<Bitmap> symbols = symbolsFor(segment);
    settings.symbolBits = bitsFor(static_cast<uint32_t>(symbols.size()));
    Bitmap bitmap = store.make(region.width, region.height, settings.isBlack);
    Contexts refinement(settings.isRefined ? 8192 : 0, 0);
    if (settings.isHuffman) {
      BitReader bits(reader.data + reader.at, reader.size - reader.at);
      const HuffmanTable codes = readSymbolCodes(bits, symbols.size());
      settings.symbolCodes = &codes;
      readInstances(settings, bitmap, symbols, nullptr, &bits, nullptr, refinement);
    } else {
      ArithmeticDecoder decoder(reader.data + reader.at, reader.size - reader.at);
      TextNumbers numbers;
      numbers.symbols.assign(size_t{2} << settings.symbolBits, 0);
      readInstances(settings, bitmap, symbols, &decoder, nullptr, &numbers, refinement);
    }
    return bitmap;
  }

  // The lengths of the codes for the symbols, themselves packed.
  static HuffmanTable readSymbolCodes(BitReader& bits, size_t count) {
    std::vector<HuffmanLine> runs;
    for (int index = 0; index < 35; ++index) runs.push_back({index, static_cast<uint8_t>(bits.bits(4)), 0});
    const HuffmanTable runCodes(std::move(runs));
    std::vector<HuffmanLine> lines;
    lines.reserve(count);
    while (lines.size() < count) {
      const int code = needed(runCodes.read(bits));
      int repeat = 1;
      uint8_t length = 0;
      if (code < 32) {
        length = static_cast<uint8_t>(code);
      } else if (code == 32) {
        demand(!lines.empty());
        length = lines.back().length;
        repeat = static_cast<int>(bits.bits(2)) + 3;
      } else {
        repeat = code == 33 ? static_cast<int>(bits.bits(3)) + 3 : static_cast<int>(bits.bits(7)) + 11;
      }
      for (; repeat > 0 && lines.size() < count; --repeat) lines.push_back({static_cast<int>(lines.size()), length, 0});
    }
    bits.align();
    return HuffmanTable(std::move(lines));
  }

  void readSymbols(const Segment& segment, ByteReader& reader) {
    const uint32_t flags = reader.number(2);
    const bool isHuffman = flags & 1, isRefined = flags & 2;
    const int kind = static_cast<int>(flags >> 10 & 3), refinementKind = static_cast<int>(flags >> 12 & 1);
    const HuffmanTable *heights = nullptr, *widths = nullptr, *sizes = nullptr, *counts = nullptr;
    if (isHuffman) {
      size_t own = 0;
      heights = chosenTable(segment, own, flags >> 2 & 3, {4, 5});
      widths = chosenTable(segment, own, flags >> 4 & 3, {2, 3});
      sizes = chosenTable(segment, own, flags >> 6 & 1, {1});
      counts = chosenTable(segment, own, flags >> 7 & 1, {1});
    }
    Offsets at{}, refinementAt{};
    if (!isHuffman) reader.readOffsets(at, kind == 0 ? 8 : 2);
    if (isRefined && refinementKind == 0) reader.readOffsets(refinementAt, 4);
    const uint32_t exported = reader.number(4), fresh = reader.number(4);
    demand(exported <= mostSymbols && fresh <= mostSymbols);

    LargeVector<Bitmap> symbols = symbolsFor(segment);
    const size_t known = symbols.size();
    symbols.reserve(known + fresh);
    SymbolDictionary dictionary;
    dictionary.generic.assign(isHuffman ? 0 : 65536, 0);
    dictionary.refinement.assign(isRefined ? 8192 : 0, 0);
    if (flags & 256) {
      for (auto number = segment.references.rbegin(); number != segment.references.rend(); ++number) {
        const auto before = dictionaries.find(*number);
        if (before == dictionaries.end()) continue;
        if (before->second.generic.size() == dictionary.generic.size()) dictionary.generic = before->second.generic;
        if (before->second.refinement.size() == dictionary.refinement.size()) dictionary.refinement = before->second.refinement;
        break;
      }
    }
    const uint8_t* const packed = reader.data + reader.at;
    const size_t packedBytes = reader.size - reader.at;
    ArithmeticDecoder decoder(packed, isHuffman ? 0 : packedBytes);
    BitReader bits(packed, packedBytes);
    NumberDecoder heightNumbers, widthNumbers, countNumbers, exportNumbers;
    TextNumbers text;
    const int symbolBits = std::max(isHuffman ? 1 : 0, bitsFor(static_cast<uint32_t>(known + fresh)));
    text.symbols.assign(isRefined ? size_t{2} << symbolBits : 0, 0);

    int height = 0;
    LargeVector<int> rowWidths;
    while (symbols.size() < known + fresh) {
      breathe();
      if (cancelled || decoder.isPastEnd()) break;
      height += needed(isHuffman ? heights->read(bits) : heightNumbers.read(decoder));
      demand(height >= 0 && height <= longestSide);
      int width = 0, total = 0;
      rowWidths.clear();
      for (;;) {
        const std::optional<int> step = isHuffman ? widths->read(bits) : widthNumbers.read(decoder);
        if (!step) break;
        demand(symbols.size() + rowWidths.size() < known + fresh);
        width += *step;
        demand(width >= 0 && width <= longestSide && total <= longestSide * 16);
        total += width;
        if (isHuffman && !isRefined) {
          rowWidths.push_back(width);
          continue;
        }
        Bitmap symbol = store.make(width, height);
        if (!isRefined) {
          readGeneric(decoder, dictionary.generic, symbol, kind, false, at, {}, cancelled);
        } else {
          const int parts = needed(isHuffman ? counts->read(bits) : countNumbers.read(decoder));
          if (parts == 1) {
            const uint32_t number = isHuffman ? bits.bits(symbolBits) : readSymbolNumber(decoder, text.symbols, symbolBits);
            const int moveX = needed(isHuffman ? standardTable(15).read(bits) : text.moveX.read(decoder)), moveY = needed(isHuffman ? standardTable(15).read(bits) : text.moveY.read(decoder));
            demand(number < symbols.size());
            if (isHuffman) {
              const int bytes = needed(standardTable(1).read(bits));
              bits.align();
              ArithmeticDecoder own(bits.rest(), bytes > 0 ? std::min<size_t>(static_cast<size_t>(bytes), bits.left()) : bits.left());
              readRefinement(own, dictionary.refinement, symbol, refinementKind, false, symbols[number], moveX, moveY, refinementAt, cancelled);
              bits.skip(static_cast<size_t>(std::max(0, bytes)));
            } else {
              readRefinement(decoder, dictionary.refinement, symbol, refinementKind, false, symbols[number], moveX, moveY, refinementAt, cancelled);
            }
          } else {
            TextSettings settings;
            settings.isHuffman = isHuffman;
            settings.isRefined = true;
            settings.corner = 1;
            settings.refinementKind = refinementKind;
            settings.at = refinementAt;
            settings.symbolBits = symbolBits;
            settings.instances = static_cast<uint32_t>(std::max(0, parts));
            settings.first = &standardTable(6);
            settings.next = &standardTable(8);
            settings.down = &standardTable(11);
            settings.moreWidth = settings.moreHeight = settings.moveX = settings.moveY = &standardTable(15);
            settings.bytes = &standardTable(1);
            readInstances(settings, symbol, symbols, isHuffman ? nullptr : &decoder, isHuffman ? &bits : nullptr, isHuffman ? nullptr : &text, dictionary.refinement);
          }
        }
        symbols.push_back(symbol);
      }
      if (isHuffman && !isRefined && !rowWidths.empty()) {
        // All symbols of one height are packed as one wide picture.
        const int bytes = needed(sizes->read(bits));
        bits.align();
        Bitmap row = store.make(std::min(total, longestSide), height);
        if (bytes == 0) {
          const size_t needs = static_cast<size_t>(row.stride) * static_cast<size_t>(height);
          demand(needs <= bits.left());
          std::memcpy(row.bits, bits.rest(), needs);
          bits.skip(needs);
        } else {
          readFax(bits.rest(), std::min<size_t>(static_cast<size_t>(std::max(0, bytes)), bits.left()), row);
          bits.skip(static_cast<size_t>(std::max(0, bytes)));
        }
        int left = 0;
        for (const int symbolWidth : rowWidths) {
          Bitmap symbol = store.make(symbolWidth, height);
          draw(symbol, row, -left, 0, Combine::Replace);
          left += symbolWidth;
          symbols.push_back(symbol);
        }
      }
    }
    demand(symbols.size() == known + fresh);

    bool isExported = false;
    for (size_t index = 0; index < symbols.size();) {
      const int run = needed(isHuffman ? standardTable(1).read(bits) : exportNumbers.read(decoder));
      demand(run >= 0 && static_cast<size_t>(run) <= symbols.size() - index);
      if (isExported) dictionary.symbols.insert(dictionary.symbols.end(), symbols.begin() + static_cast<ptrdiff_t>(index), symbols.begin() + static_cast<ptrdiff_t>(index) + run);
      index += static_cast<size_t>(run);
      isExported = !isExported;
      demand(++exportRuns < 10 * mostSymbols);
    }
    if (!(flags & 512)) {
      dictionary.generic = {};
      dictionary.refinement = {};
    }
    dictionaries[segment.number] = std::move(dictionary);
  }

  // ---- Patterns ----

  void readPatterns(const Segment& segment, ByteReader& reader) {
    const uint32_t flags = reader.number(1);
    const int kind = static_cast<int>(flags >> 1 & 3), width = static_cast<int>(reader.number(1)), height = static_cast<int>(reader.number(1));
    const uint32_t last = reader.number(4);
    demand(width > 0 && height > 0 && last < 65536 && static_cast<int64_t>(last + 1) * width <= 4000000);
    // Wider than any page may be, so not through make().
    Bitmap all;
    all.width = static_cast<int>(last + 1) * width;
    all.height = height;
    all.stride = (all.width + 7) / 8;
    LargeVector<uint8_t> bits(static_cast<size_t>(all.stride) * static_cast<size_t>(height), 0);
    all.bits = bits.data();
    if (flags & 1) {
      readFax(reader.data + reader.at, reader.size - reader.at, all);
    } else {
      const Offsets at = {static_cast<int8_t>(-width), 0, -3, -1, 2, -2, -2, -2};
      Contexts contexts(65536, 0);
      ArithmeticDecoder decoder(reader.data + reader.at, reader.size - reader.at);
      readGeneric(decoder, contexts, all, kind, false, at, {}, cancelled);
    }
    LargeVector<Bitmap>& patterns = patternSets[segment.number];
    for (uint32_t index = 0; index <= last; ++index) {
      Bitmap pattern = store.make(width, height);
      draw(pattern, all, -static_cast<int>(index) * width, 0, Combine::Replace);
      patterns.push_back(pattern);
    }
  }

  Bitmap readHalftone(const Segment& segment, ByteReader& reader, const RegionInfo& region) {
    const uint32_t flags = reader.number(1);
    const int kind = static_cast<int>(flags >> 1 & 3);
    const uint32_t gridWidth = reader.number(4), gridHeight = reader.number(4);
    const auto gridX = static_cast<int32_t>(reader.number(4)), gridY = static_cast<int32_t>(reader.number(4));
    const auto stepX = static_cast<int32_t>(reader.number(2)), stepY = static_cast<int32_t>(reader.number(2));
    demand(gridWidth <= 20000 && gridHeight <= 20000);
    const LargeVector<Bitmap>* patterns = nullptr;
    for (const uint32_t number : segment.references) {
      if (const auto known = patternSets.find(number); known != patternSets.end()) patterns = &known->second;
    }
    demand(patterns && !patterns->empty());
    const Bitmap& model = patterns->front();
    const auto combine = static_cast<Combine>(std::min<uint32_t>(flags >> 4 & 7, 4));
    Bitmap bitmap = store.make(region.width, region.height, (flags & 128) != 0);
    const auto placeOf = [&](int row, int column) {
      return std::pair{static_cast<int>((static_cast<int64_t>(gridX) + static_cast<int64_t>(row) * stepY + static_cast<int64_t>(column) * stepX) >> 8), static_cast<int>((static_cast<int64_t>(gridY) + static_cast<int64_t>(row) * stepX - static_cast<int64_t>(column) * stepY) >> 8)};
    };
    const int columns = static_cast<int>(gridWidth), rows = static_cast<int>(gridHeight);
    Skip skip;
    Bitmap skipped;
    if (flags & 8) {
      skipped = store.make(columns, rows);
      for (int row = 0; row < rows; ++row) {
        for (int column = 0; column < columns; ++column) {
          const auto [x, y] = placeOf(row, column);
          if (x + model.width <= 0 || x >= region.width || y + model.height <= 0 || y >= region.height) skipped.set(column, row);
        }
      }
      skip.bitmap = &skipped;
    }
    const int planes = bitsFor(static_cast<uint32_t>(patterns->size()));
    LargeVector<uint16_t> values(static_cast<size_t>(columns) * static_cast<size_t>(rows), 0);
    const Offsets at = {static_cast<int8_t>(kind <= 1 ? 3 : 2), -1, -3, -1, 2, -2, -2, -2};
    Contexts contexts(flags & 1 ? 0 : 65536, 0);
    ArithmeticDecoder decoder(reader.data + reader.at, reader.size - reader.at);
    size_t faxAt = reader.at;
    for (int plane = planes - 1; plane >= 0; --plane) {
      const Store::Mark before = store.mark();
      Bitmap bits = store.make(columns, rows);
      if (flags & 1) faxAt = std::min(reader.size, faxAt + readFax(reader.data + faxAt, reader.size - faxAt, bits));
      else readGeneric(decoder, contexts, bits, kind, false, at, skip, cancelled);
      for (int row = 0; row < rows; ++row) {
        for (int column = 0; column < columns; ++column) {
          // Gray code: each bit only says whether it differs from the one above.
          uint16_t& value = values[static_cast<size_t>(row) * gridWidth + static_cast<size_t>(column)];
          value = static_cast<uint16_t>(value << 1 | ((value & 1) ^ bits.get(column, row)));
        }
      }
      store.release(before);
    }
    for (int row = 0; row < rows; ++row) {
      if (row % 16 == 0) breathe();
      if (cancelled) break;
      for (int column = 0; column < columns; ++column) {
        const auto [x, y] = placeOf(row, column);
        const size_t number = std::min<size_t>(values[static_cast<size_t>(row) * gridWidth + static_cast<size_t>(column)], patterns->size() - 1);
        draw(bitmap, (*patterns)[number], x, y, combine);
      }
    }
    return bitmap;
  }

  void readTable(const Segment& segment, ByteReader& reader) {
    const uint32_t flags = reader.number(1);
    const auto low = static_cast<int32_t>(reader.number(4)), high = static_cast<int32_t>(reader.number(4));
    const int lengthBits = static_cast<int>(flags >> 1 & 7) + 1, extraBits = static_cast<int>(flags >> 4 & 7) + 1;
    BitReader bits(reader.data + reader.at, reader.size - reader.at);
    std::vector<HuffmanLine> lines;
    int64_t at = low;
    while (at < high) {
      demand(lines.size() < 5000);
      const auto length = static_cast<uint8_t>(bits.bits(lengthBits)), extra = static_cast<uint8_t>(bits.bits(extraBits));
      demand(extra <= 32);
      lines.push_back({static_cast<int>(at), length, extra});
      at += int64_t{1} << extra;
    }
    lines.push_back({low - 1, static_cast<uint8_t>(bits.bits(lengthBits)), 32, 'l'});
    lines.push_back({static_cast<int>(std::min<int64_t>(at, INT32_MAX)), static_cast<uint8_t>(bits.bits(lengthBits)), 32});
    if (flags & 1) lines.push_back({0, static_cast<uint8_t>(bits.bits(lengthBits)), 0, 'o'});
    tables.emplace(segment.number, HuffmanTable(std::move(lines)));
  }

  int pageWidth, pageHeight;
  const std::atomic<bool>& cancelled;
  Store store;
  std::map<uint32_t, SymbolDictionary> dictionaries;
  std::map<uint32_t, LargeVector<Bitmap>> patternSets;
  std::map<uint32_t, Bitmap> regions;
  std::map<uint32_t, HuffmanTable> tables;
  uint32_t exportRuns = 0;
};

}  // namespace

bool decodeJbig2(const Bytes& globals, const Bytes& data, int width, int height, const std::atomic<bool>& cancelled, const std::function<bool(const uint8_t* row)>& sink) {
  const auto decoder = std::make_unique<Decoder>(width, height, cancelled);
  for (const Bytes* part : {&globals, &data}) {
    try {
      decoder->read(*part);
    } catch (const Nonsense&) {
      decoder->hasDamage = true;
    }
  }
  if (!decoder->hasPage || cancelled) return false;
  LargeVector<uint8_t> row(static_cast<size_t>(width + 7) / 8 + 1);
  const Bitmap& page = decoder->page;
  for (int y = 0; y < height; ++y) {
    std::fill(row.begin(), row.end(), 0);
    if (y < page.height) std::memcpy(row.data(), page.bits + static_cast<size_t>(y) * static_cast<size_t>(page.stride), std::min<size_t>(static_cast<size_t>(page.stride), static_cast<size_t>(width + 7) / 8));
    if (!sink(row.data())) break;
  }
  return true;
}

}  // namespace cyborg::pdf
