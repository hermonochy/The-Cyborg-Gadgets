#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>

#include "../core/Memory.h"

namespace cyborg {

// Compresses a stream into the zlib format that PNG uses. Looks for repeats in the last 32 KB and writes them with the
// fixed code table: a little larger than what a PC produces, but with 200 KB of PSRAM and one pass over the data.
class Deflater {
 public:
  using Sink = std::function<bool(const uint8_t* data, size_t length)>;

  explicit Deflater(Sink output) : sink(std::move(output)) {}
  bool begin();  // False when memory is short.
  bool write(const uint8_t* data, size_t length);
  bool finish();

 private:
  static constexpr size_t windowBytes = 32768;
  static constexpr size_t bufferBytes = windowBytes * 3;
  static constexpr size_t hashSize = 16384;
  static constexpr size_t outputBytes = 4096;

  void compress(bool isLast);
  void putBits(uint32_t bits, int count);
  void putCode(uint32_t code, int length);  // Huffman codes go out with their first bit first.
  void putLiteral(int symbol);
  void putMatch(size_t length, size_t distance);
  void flushOutput();

  Sink sink;
  HeapArray<uint8_t> window;
  HeapArray<int32_t> heads;      // Latest position for each hash; negative when none.
  HeapArray<uint8_t> output;
  size_t filled = 0;
  size_t done = 0;
  size_t outputLength = 0;
  uint32_t bitBuffer = 0;
  int bitCount = 0;
  uint32_t sumA = 1, sumB = 0;
  bool hasFailed = false;
};

}  // namespace cyborg
