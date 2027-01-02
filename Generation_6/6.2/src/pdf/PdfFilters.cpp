#include "PdfFilters.h"

#include <algorithm>
#include <array>
#include <cstdlib>

#include "../media/Inflater.h"

namespace cyborg::pdf {

namespace {

class FlateFilter : public Filter {
 public:
  bool write(const uint8_t* data, size_t length, const Sink& sink) override {
    bool isWanted = true;
    const bool isFine = inflater.write(data, length, [&](const uint8_t* bytes, size_t count) { return isWanted = sink(bytes, count); });
    return isFine && isWanted && !inflater.isFinished();
  }

 private:
  Inflater inflater;
};

class HexFilter : public Filter {
 public:
  bool write(const uint8_t* data, size_t length, const Sink& sink) override {
    Bytes out;
    out.reserve(length / 2 + 1);
    for (size_t index = 0; index < length; ++index) {
      const uint8_t c = data[index];
      if (c == '>') {
        if (high >= 0) out.push_back(static_cast<uint8_t>(high << 4));
        sink(out.data(), out.size());
        return false;
      }
      const int digit = c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1;
      if (digit < 0) continue;
      if (high < 0) {
        high = digit;
      } else {
        out.push_back(static_cast<uint8_t>(high << 4 | digit));
        high = -1;
      }
    }
    return sink(out.data(), out.size());
  }

 private:
  int high = -1;
};

class Ascii85Filter : public Filter {
 public:
  bool write(const uint8_t* data, size_t length, const Sink& sink) override {
    Bytes out;
    out.reserve(length);
    for (size_t index = 0; index < length; ++index) {
      const uint8_t c = data[index];
      if (c == '~') {
        flush(out);
        sink(out.data(), out.size());
        return false;
      }
      if (c == 'z' && count == 0) {
        out.insert(out.end(), 4, 0);
      } else if (c >= '!' && c <= 'u') {
        group = group * 85 + (c - '!');
        if (++count == 5) {
          for (int shift = 24; shift >= 0; shift -= 8) out.push_back(static_cast<uint8_t>(group >> shift));
          group = 0;
          count = 0;
        }
      }
    }
    return sink(out.data(), out.size());
  }
  bool finish(const Sink& sink) override {
    Bytes out;
    flush(out);
    return sink(out.data(), out.size());
  }

 private:
  void flush(Bytes& out) {
    if (count < 2) return;
    const int bytes = count - 1;
    for (; count < 5; ++count) group = group * 85 + 84;
    for (int index = 0; index < bytes; ++index) out.push_back(static_cast<uint8_t>(group >> (24 - 8 * index)));
    group = 0;
    count = 0;
  }
  uint32_t group = 0;
  int count = 0;
};

class RunLengthFilter : public Filter {
 public:
  bool write(const uint8_t* data, size_t length, const Sink& sink) override {
    Bytes out;
    for (size_t index = 0; index < length; ++index) {
      const uint8_t c = data[index];
      if (literal > 0) {
        out.push_back(c);
        --literal;
      } else if (repeat > 0) {
        out.insert(out.end(), static_cast<size_t>(repeat), c);
        repeat = 0;
      } else if (c == 128) {
        sink(out.data(), out.size());
        return false;
      } else if (c < 128) {
        literal = c + 1;
      } else {
        repeat = 257 - c;
      }
    }
    return sink(out.data(), out.size());
  }

 private:
  int literal = 0, repeat = 0;
};

class LzwFilter : public Filter {
 public:
  explicit LzwFilter(bool changesEarly) : early(changesEarly ? 1 : 0), previous(4096), last(4096), lengths(4096) {}
  bool write(const uint8_t* data, size_t length, const Sink& sink) override {
    Bytes out;
    for (size_t index = 0; index < length; ++index) {
      bits = bits << 8 | data[index];
      held += 8;
      if (held < width) continue;
      const int code = static_cast<int>(bits >> (held - width) & ((1u << width) - 1));
      held -= width;
      if (code == 257) {
        sink(out.data(), out.size());
        return false;
      }
      if (code == 256) {
        next = 258;
        width = 9;
        before = -1;
        continue;
      }
      if (code > next || (code == next && before < 0)) return false;
      const int known = code < next && code != next ? code : before;
      const size_t start = out.size();
      const size_t count = (known < 256 ? 1 : lengths[static_cast<size_t>(known)]) + (known == code ? 0 : 1);
      out.resize(start + count);
      size_t at = start + count - (known == code ? 0 : 1);
      for (int entry = known; at > start; entry = previous[static_cast<size_t>(entry)]) out[--at] = entry < 256 ? static_cast<uint8_t>(entry) : last[static_cast<size_t>(entry)];
      if (known != code) out[start + count - 1] = out[start];
      if (before >= 0 && next < 4096) {
        previous[static_cast<size_t>(next)] = static_cast<uint16_t>(before);
        last[static_cast<size_t>(next)] = out[start];
        lengths[static_cast<size_t>(next)] = static_cast<uint16_t>((before < 256 ? 1 : lengths[static_cast<size_t>(before)]) + 1);
        ++next;
      }
      before = code;
      width = next + early >= 2048 ? 12 : next + early >= 1024 ? 11 : next + early >= 512 ? 10 : 9;
      if (out.size() > 32768) {
        if (!sink(out.data(), out.size())) return false;
        out.clear();
      }
    }
    return sink(out.data(), out.size());
  }

 private:
  int early, next = 258, width = 9, before = -1, held = 0;
  uint32_t bits = 0;
  LargeVector<uint16_t> previous;
  LargeVector<uint8_t> last;
  LargeVector<uint16_t> lengths;
};

class Predictor : public Filter {
 public:
  Predictor(int kind, int colors, int bitsPerComponent, int columns)
      : isPng(kind >= 10), bits(bitsPerComponent), channels(colors), pixelBytes(static_cast<size_t>(std::max(1, colors * bitsPerComponent / 8))),
        rowBytes((static_cast<size_t>(columns) * static_cast<size_t>(colors * bitsPerComponent) + 7) / 8), row(rowBytes), above(rowBytes) {}
  bool write(const uint8_t* data, size_t length, const Sink& sink) override {
    while (length > 0) {
      if (isPng && needsKind) {
        kind = *data++;
        --length;
        needsKind = false;
        continue;
      }
      const size_t count = std::min(length, rowBytes - filled);
      std::copy(data, data + count, row.begin() + static_cast<std::ptrdiff_t>(filled));
      filled += count;
      data += count;
      length -= count;
      if (filled < rowBytes) break;
      undo();
      if (!sink(row.data(), rowBytes)) return false;
      std::swap(row, above);
      filled = 0;
      needsKind = true;
    }
    return true;
  }
  bool finish(const Sink& sink) override {
    if (filled == 0) return true;
    std::fill(row.begin() + static_cast<std::ptrdiff_t>(filled), row.end(), 0);
    undo();
    return sink(row.data(), filled);
  }

 private:
  void undo() {
    if (isPng) {
      for (size_t index = 0; index < rowBytes; ++index) {
        const int left = index >= pixelBytes ? row[index - pixelBytes] : 0, up = above[index], corner = index >= pixelBytes ? above[index - pixelBytes] : 0;
        int guess = 0;
        if (kind == 1) guess = left;
        if (kind == 2) guess = up;
        if (kind == 3) guess = (left + up) / 2;
        if (kind == 4) {
          const int sum = left + up - corner, a = std::abs(sum - left), b = std::abs(sum - up), c = std::abs(sum - corner);
          guess = a <= b && a <= c ? left : b <= c ? up : corner;
        }
        row[index] = static_cast<uint8_t>(row[index] + guess);
      }
    } else if (bits == 8) {
      for (size_t index = pixelBytes; index < rowBytes; ++index) row[index] = static_cast<uint8_t>(row[index] + row[index - pixelBytes]);
    } else if (bits == 16) {
      for (size_t index = pixelBytes; index + 1 < rowBytes; index += 2) {
        const int sum = (row[index] << 8 | row[index + 1]) + (row[index - pixelBytes] << 8 | row[index - pixelBytes + 1]);
        row[index] = static_cast<uint8_t>(sum >> 8);
        row[index + 1] = static_cast<uint8_t>(sum);
      }
    } else {
      std::array<int, 8> before{};
      const int mask = (1 << bits) - 1, samples = static_cast<int>(rowBytes * 8 / static_cast<size_t>(bits));
      for (int sample = 0; sample < samples; ++sample) {
        const size_t byte = static_cast<size_t>(sample * bits / 8);
        const int shift = 8 - bits - sample * bits % 8;
        int& held = before[static_cast<size_t>(sample % channels % 8)];
        held = (held + (row[byte] >> shift)) & mask;
        row[byte] = static_cast<uint8_t>((row[byte] & ~(mask << shift)) | held << shift);
      }
    }
  }

  bool isPng, needsKind = true;
  int bits, channels, kind = 0;
  size_t pixelBytes, rowBytes, filled = 0;
  Bytes row, above;
};

}  // namespace

std::unique_ptr<Filter> makeFilter(std::string_view name) {
  if (name == "FlateDecode" || name == "Fl") return std::make_unique<FlateFilter>();
  if (name == "ASCIIHexDecode" || name == "AHx") return std::make_unique<HexFilter>();
  if (name == "ASCII85Decode" || name == "A85") return std::make_unique<Ascii85Filter>();
  if (name == "RunLengthDecode" || name == "RL") return std::make_unique<RunLengthFilter>();
  return nullptr;
}

std::unique_ptr<Filter> makeLzwFilter(bool changesEarly) { return std::make_unique<LzwFilter>(changesEarly); }

std::unique_ptr<Filter> makePredictor(int predictor, int colors, int bitsPerComponent, int columns) {
  if (predictor < 2) return nullptr;
  if (colors < 1 || colors > 32 || columns < 1 || columns > 100000 || (bitsPerComponent != 1 && bitsPerComponent != 2 && bitsPerComponent != 4 && bitsPerComponent != 8 && bitsPerComponent != 16)) return nullptr;
  return std::make_unique<Predictor>(predictor, colors, bitsPerComponent, columns);
}

// ---- Fax ----

namespace {

// Lengths of runs as they are written, from the standard: code, number of bits, length.
struct RunCode {
  uint16_t code;
  uint8_t bits;
  uint16_t run;
};
constexpr RunCode whiteCodes[] = {
    {0x35, 8, 0},    {0x07, 6, 1},    {0x07, 4, 2},    {0x08, 4, 3},    {0x0B, 4, 4},    {0x0C, 4, 5},    {0x0E, 4, 6},    {0x0F, 4, 7},    {0x13, 5, 8},    {0x14, 5, 9},    {0x07, 5, 10},   {0x08, 5, 11},   {0x08, 6, 12},
    {0x03, 6, 13},   {0x34, 6, 14},   {0x35, 6, 15},   {0x2A, 6, 16},   {0x2B, 6, 17},   {0x27, 7, 18},   {0x0C, 7, 19},   {0x08, 7, 20},   {0x17, 7, 21},   {0x03, 7, 22},   {0x04, 7, 23},   {0x28, 7, 24},   {0x2B, 7, 25},
    {0x13, 7, 26},   {0x24, 7, 27},   {0x18, 7, 28},   {0x02, 8, 29},   {0x03, 8, 30},   {0x1A, 8, 31},   {0x1B, 8, 32},   {0x12, 8, 33},   {0x13, 8, 34},   {0x14, 8, 35},   {0x15, 8, 36},   {0x16, 8, 37},   {0x17, 8, 38},
    {0x28, 8, 39},   {0x29, 8, 40},   {0x2A, 8, 41},   {0x2B, 8, 42},   {0x2C, 8, 43},   {0x2D, 8, 44},   {0x04, 8, 45},   {0x05, 8, 46},   {0x0A, 8, 47},   {0x0B, 8, 48},   {0x52, 8, 49},   {0x53, 8, 50},   {0x54, 8, 51},
    {0x55, 8, 52},   {0x24, 8, 53},   {0x25, 8, 54},   {0x58, 8, 55},   {0x59, 8, 56},   {0x5A, 8, 57},   {0x5B, 8, 58},   {0x4A, 8, 59},   {0x4B, 8, 60},   {0x32, 8, 61},   {0x33, 8, 62},   {0x34, 8, 63},   {0x1B, 5, 64},
    {0x12, 5, 128},  {0x17, 6, 192},  {0x37, 7, 256},  {0x36, 8, 320},  {0x37, 8, 384},  {0x64, 8, 448},  {0x65, 8, 512},  {0x68, 8, 576},  {0x67, 8, 640},  {0xCC, 9, 704},  {0xCD, 9, 768},  {0xD2, 9, 832},  {0xD3, 9, 896},
    {0xD4, 9, 960},  {0xD5, 9, 1024}, {0xD6, 9, 1088}, {0xD7, 9, 1152}, {0xD8, 9, 1216}, {0xD9, 9, 1280}, {0xDA, 9, 1344}, {0xDB, 9, 1408}, {0x98, 9, 1472}, {0x99, 9, 1536}, {0x9A, 9, 1600}, {0x18, 6, 1664}, {0x9B, 9, 1728}};
constexpr RunCode blackCodes[] = {
    {0x37, 10, 0},    {0x02, 3, 1},     {0x03, 2, 2},     {0x02, 2, 3},     {0x03, 3, 4},     {0x03, 4, 5},     {0x02, 4, 6},     {0x03, 5, 7},     {0x05, 6, 8},     {0x04, 6, 9},     {0x04, 7, 10},    {0x05, 7, 11},    {0x07, 7, 12},
    {0x04, 8, 13},    {0x07, 8, 14},    {0x18, 9, 15},    {0x17, 10, 16},   {0x18, 10, 17},   {0x08, 10, 18},   {0x67, 11, 19},   {0x68, 11, 20},   {0x6C, 11, 21},   {0x37, 11, 22},   {0x28, 11, 23},   {0x17, 11, 24},   {0x18, 11, 25},
    {0xCA, 12, 26},   {0xCB, 12, 27},   {0xCC, 12, 28},   {0xCD, 12, 29},   {0x68, 12, 30},   {0x69, 12, 31},   {0x6A, 12, 32},   {0x6B, 12, 33},   {0xD2, 12, 34},   {0xD3, 12, 35},   {0xD4, 12, 36},   {0xD5, 12, 37},   {0xD6, 12, 38},
    {0xD7, 12, 39},   {0x6C, 12, 40},   {0x6D, 12, 41},   {0xDA, 12, 42},   {0xDB, 12, 43},   {0x54, 12, 44},   {0x55, 12, 45},   {0x56, 12, 46},   {0x57, 12, 47},   {0x64, 12, 48},   {0x65, 12, 49},   {0x52, 12, 50},   {0x53, 12, 51},
    {0x24, 12, 52},   {0x37, 12, 53},   {0x38, 12, 54},   {0x27, 12, 55},   {0x28, 12, 56},   {0x58, 12, 57},   {0x59, 12, 58},   {0x2B, 12, 59},   {0x2C, 12, 60},   {0x5A, 12, 61},   {0x66, 12, 62},   {0x67, 12, 63},   {0x0F, 10, 64},
    {0xC8, 12, 128},  {0xC9, 12, 192},  {0x5B, 12, 256},  {0x33, 12, 320},  {0x34, 12, 384},  {0x35, 12, 448},  {0x6C, 13, 512},  {0x6D, 13, 576},  {0x4A, 13, 640},  {0x4B, 13, 704},  {0x4C, 13, 768},  {0x4D, 13, 832},  {0x72, 13, 896},
    {0x73, 13, 960},  {0x74, 13, 1024}, {0x75, 13, 1088}, {0x76, 13, 1152}, {0x77, 13, 1216}, {0x52, 13, 1280}, {0x53, 13, 1344}, {0x54, 13, 1408}, {0x55, 13, 1472}, {0x5A, 13, 1536}, {0x5B, 13, 1600}, {0x64, 13, 1664}, {0x65, 13, 1728}};
constexpr RunCode longCodes[] = {{0x08, 11, 1792}, {0x0C, 11, 1856}, {0x0D, 11, 1920}, {0x12, 12, 1984}, {0x13, 12, 2048}, {0x14, 12, 2112}, {0x15, 12, 2176},
                                 {0x16, 12, 2240}, {0x17, 12, 2304}, {0x1C, 12, 2368}, {0x1D, 12, 2432}, {0x1E, 12, 2496}, {0x1F, 12, 2560}};

constexpr int tableBits = 13;
struct RunEntry {
  int16_t run = -1;
  uint8_t bits = 0;
};

class FaxReader {
 public:
  FaxReader(const uint8_t* data, size_t length) : bytes(data), total(length * 8) {
    for (LargeVector<RunEntry>* table : {&white, &black}) {
      table->resize(1u << tableBits);
      const auto fill = [&](const RunCode& code) {
        const uint32_t first = static_cast<uint32_t>(code.code) << (tableBits - code.bits);
        for (uint32_t index = 0; index < 1u << (tableBits - code.bits); ++index) (*table)[first + index] = {static_cast<int16_t>(code.run), code.bits};
      };
      if (table == &white) std::for_each(std::begin(whiteCodes), std::end(whiteCodes), fill);
      if (table == &black) std::for_each(std::begin(blackCodes), std::end(blackCodes), fill);
      std::for_each(std::begin(longCodes), std::end(longCodes), fill);
    }
  }
  uint32_t peek(int count) const {
    uint32_t value = 0;
    size_t bit = at;
    for (int left = count; left > 0;) {
      const int inByte = 8 - static_cast<int>(bit % 8), take = std::min(left, inByte);
      const uint32_t byte = bit / 8 < total / 8 ? bytes[bit / 8] : 0;
      value = value << take | (byte >> (inByte - take) & ((1u << take) - 1));
      bit += static_cast<size_t>(take);
      left -= take;
    }
    return value;
  }
  void skip(int count) { at += static_cast<size_t>(count); }
  bool isAtEnd() const { return at >= total; }
  void align() { at = (at + 7) / 8 * 8; }
  size_t position() const { return std::min(at, total) / 8; }
  int run(bool isBlack) {  // -1 for anything that is none.
    int sum = 0;
    for (;;) {
      const RunEntry entry = (isBlack ? black : white)[peek(tableBits)];
      if (entry.run < 0) return -1;
      skip(entry.bits);
      sum += entry.run;
      if (entry.run < 64) return sum;
    }
  }

 private:
  const uint8_t* bytes;
  size_t total, at = 0;
  LargeVector<RunEntry> white, black;
};

bool readFaxRows(FaxReader& reader, const FaxOptions& options, const std::function<bool(const uint8_t* row)>& sink) {
  const int columns = options.columns;
  // A row is kept as the places where its colour changes, starting with white, and closed by the width.
  LargeVector<int> above(static_cast<size_t>(columns) + 4, columns), changes;
  changes.reserve(static_cast<size_t>(columns) + 4);
  Bytes row((static_cast<size_t>(columns) + 7) / 8);
  constexpr uint32_t endOfLine = 1;
  int damaged = 0;
  for (int number = 0; options.rows <= 0 || number < options.rows; ++number) {
    if (reader.isAtEnd() || damaged > 20) break;
    if (options.isByteAligned) reader.align();
    // Marks between the lines, with filling in front.
    bool isEnd = false, sawMark = false;
    while (!reader.isAtEnd() && reader.peek(12) <= endOfLine && options.k >= 0) {
      if (reader.peek(12) == endOfLine) {
        reader.skip(12);
        if (sawMark) isEnd = true;
        sawMark = true;
        if (options.k > 0 && isEnd) reader.skip(1);
      } else {
        reader.skip(1);
      }
    }
    if (options.k < 0 && reader.peek(24) == 0x001001) isEnd = true;
    if (isEnd || reader.isAtEnd()) break;
    bool isTwoDimensional = options.k < 0;
    if (options.k > 0) {
      isTwoDimensional = reader.peek(1) == 0;
      reader.skip(1);
    }
    changes.clear();
    bool isFine = true, isBlack = false;
    int position = 0;
    if (!isTwoDimensional) {
      while (position < columns) {
        const int run = reader.run(isBlack);
        if (run < 0) {
          isFine = false;
          break;
        }
        position = std::min(columns, position + run);
        changes.push_back(position);
        isBlack = !isBlack;
      }
    } else {
      position = -1;
      size_t reference = 0;
      while (position < columns) {
        // b1 is the first change above to the right of here and to the other colour; b2 is the one after it.
        while (reference > 0 && above[reference - 1] > position) --reference;
        while (above[reference] <= position && above[reference] < columns) ++reference;
        if ((reference % 2 == 0) == isBlack && above[reference] < columns) ++reference;
        const int b1 = above[reference], b2 = b1 < columns ? above[reference + 1] : columns;
        const auto vertical = [&](int bits, int offset) {
          reader.skip(bits);
          position = std::clamp(b1 + offset, 0, columns);
          changes.push_back(position);
          isBlack = !isBlack;
          if (position >= columns) position = columns;
        };
        const uint32_t code = reader.peek(7);
        if (code & 0x40) vertical(1, 0);
        else if (code >> 4 == 3) vertical(3, 1);
        else if (code >> 4 == 2) vertical(3, -1);
        else if (code >> 4 == 1) {
          reader.skip(3);
          const int first = reader.run(isBlack), second = first < 0 ? -1 : reader.run(!isBlack);
          if (second < 0) {
            isFine = false;
            break;
          }
          const int start = std::max(position, 0);
          changes.push_back(std::min(columns, start + first));
          position = std::min(columns, start + first + second);
          changes.push_back(position);
        } else if (code >> 3 == 1) {
          reader.skip(4);
          position = b2;
        } else if (code >> 1 == 3) vertical(6, 2);
        else if (code >> 1 == 2) vertical(6, -2);
        else if (code == 3) vertical(7, 3);
        else if (code == 2) vertical(7, -3);
        else {
          isFine = false;
          break;
        }
      }
    }
    if (!isFine) {
      ++damaged;
      if (options.k < 0) break;  // Everything after it depends on this row.
      while (!reader.isAtEnd() && reader.peek(12) != endOfLine) reader.skip(1);
    }
    std::fill(row.begin(), row.end(), options.isBlackOne ? 0x00 : 0xFF);
    int from = 0;
    bool paintsBlack = false;
    const auto paint = [&](int end) {
      if (paintsBlack) {
        for (int x = from; x < end; ++x) {
          if (x % 8 == 0 && end - x >= 8) {
            row[static_cast<size_t>(x / 8)] = options.isBlackOne ? 0xFF : 0x00;
            x += 7;
            continue;
          }
          const auto mask = static_cast<uint8_t>(0x80 >> (x % 8));
          options.isBlackOne ? row[static_cast<size_t>(x / 8)] |= mask : row[static_cast<size_t>(x / 8)] &= static_cast<uint8_t>(~mask);
        }
      }
      from = std::max(from, end);
      paintsBlack = !paintsBlack;
    };
    for (const int change : changes) paint(change);
    if (!sink(row.data())) return true;
    above.assign(changes.begin(), changes.end());
    above.insert(above.end(), 4, columns);
  }
  return true;
}

}  // namespace

bool decodeFax(const uint8_t* data, size_t length, const FaxOptions& options, const std::function<bool(const uint8_t* row)>& sink, size_t* used) {
  if (options.columns < 1 || options.columns > 65535) return false;
  FaxReader reader(data, length);
  const bool isFine = readFaxRows(reader, options, sink);
  if (used) {
    if (reader.peek(24) == 0x001001) reader.skip(24);
    reader.align();
    *used = reader.position();
  }
  return isFine;
}

}  // namespace cyborg::pdf
