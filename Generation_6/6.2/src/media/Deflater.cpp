#include "Deflater.h"

#include <algorithm>
#include <cstring>

namespace cyborg {

namespace {

constexpr size_t shortestMatch = 3;
constexpr size_t longestMatch = 258;
constexpr uint32_t checksumBase = 65521;

struct LengthCode {
  uint16_t base;
  uint8_t extraBits;
};
constexpr LengthCode lengthCodes[] = {{3, 0},  {4, 0},  {5, 0},  {6, 0},  {7, 0},  {8, 0},  {9, 0},   {10, 0},  {11, 1},  {13, 1},
                                      {15, 1}, {17, 1}, {19, 2}, {23, 2}, {27, 2}, {31, 2}, {35, 3},  {43, 3},  {51, 3},  {59, 3},
                                      {67, 4}, {83, 4}, {99, 4}, {115, 4}, {131, 5}, {163, 5}, {195, 5}, {227, 5}, {258, 0}};
constexpr LengthCode distanceCodes[] = {{1, 0},   {2, 0},   {3, 0},   {4, 0},   {5, 1},    {7, 1},    {9, 2},    {13, 2},   {17, 3},   {25, 3},
                                        {33, 4},  {49, 4},  {65, 5},  {97, 5},  {129, 6},  {193, 6},  {257, 7},  {385, 7},  {513, 8},  {769, 8},
                                        {1025, 9}, {1537, 9}, {2049, 10}, {3073, 10}, {4097, 11}, {6145, 11}, {8193, 12}, {12289, 12}, {16385, 13}, {24577, 13}};

template <size_t count>
int codeFor(const LengthCode (&codes)[count], size_t value) {
  return static_cast<int>(std::upper_bound(std::begin(codes), std::end(codes), value, [](size_t wanted, const LengthCode& code) { return wanted < code.base; }) -
                          std::begin(codes)) - 1;
}

uint32_t hashOf(const uint8_t* data) { return ((data[0] << 16 | data[1] << 8 | data[2]) * 2654435761u) >> 18; }

}  // namespace

bool Deflater::begin() {
  window = allocateLarge<uint8_t>(bufferBytes);
  heads = allocateLarge<int32_t>(hashSize);
  output = allocateLarge<uint8_t>(outputBytes);
  if (!window || !heads || !output) return false;
  std::fill_n(heads.get(), hashSize, -1);
  output[0] = 0x78;
  output[1] = 0x01;
  outputLength = 2;
  putBits(1, 1);  // A single, final block...
  putBits(1, 2);  // ...with the fixed codes.
  return true;
}

bool Deflater::write(const uint8_t* data, size_t length) {
  while (length > 0 && !hasFailed) {
    if (filled == bufferBytes) {
      compress(false);
      // Keep what later matches may refer to.
      const size_t dropped = done - windowBytes;
      std::memmove(window.get(), window.get() + dropped, filled - dropped);
      filled -= dropped;
      done -= dropped;
      for (size_t index = 0; index < hashSize; ++index) heads[index] = heads[index] < static_cast<int32_t>(dropped) ? -1 : heads[index] - static_cast<int32_t>(dropped);
    }
    const size_t count = std::min(length, bufferBytes - filled);
    std::memcpy(window.get() + filled, data, count);
    for (size_t index = 0; index < count; ++index) {
      sumA += data[index];
      sumB += sumA;
      if ((index & 2047) == 2047) sumA %= checksumBase, sumB %= checksumBase;
    }
    sumA %= checksumBase;
    sumB %= checksumBase;
    filled += count;
    data += count;
    length -= count;
  }
  return !hasFailed;
}

void Deflater::compress(bool isLast) {
  const size_t end = isLast ? filled : filled - longestMatch;
  const uint8_t* bytes = window.get();
  while (done < end) {
    size_t matched = 0, distance = 0;
    if (filled - done >= shortestMatch) {
      const uint32_t hash = hashOf(bytes + done);
      const int32_t candidate = heads[hash];
      heads[hash] = static_cast<int32_t>(done);
      if (candidate >= 0 && done - static_cast<size_t>(candidate) <= windowBytes) {
        const size_t limit = std::min(longestMatch, filled - done);
        const uint8_t *earlier = bytes + candidate, *here = bytes + done;
        while (matched < limit && earlier[matched] == here[matched]) ++matched;
        distance = done - static_cast<size_t>(candidate);
      }
    }
    if (matched >= shortestMatch) {
      putMatch(matched, distance);
      // Remembering a few positions inside a match finds most later repeats at a fraction of the time.
      const size_t next = done + matched;
      for (size_t position = done + 1; position < next && position + shortestMatch <= filled && position < done + 8; ++position) {
        heads[hashOf(bytes + position)] = static_cast<int32_t>(position);
      }
      done = next;
    } else {
      putLiteral(bytes[done++]);
    }
  }
}

void Deflater::putBits(uint32_t bits, int count) {
  bitBuffer |= bits << bitCount;
  bitCount += count;
  while (bitCount >= 8) {
    output[outputLength++] = static_cast<uint8_t>(bitBuffer);
    bitBuffer >>= 8;
    bitCount -= 8;
    if (outputLength == outputBytes) flushOutput();
  }
}

void Deflater::putCode(uint32_t code, int length) {
  uint32_t reversed = 0;
  for (int bit = 0; bit < length; ++bit) reversed |= (code >> bit & 1) << (length - 1 - bit);
  putBits(reversed, length);
}

void Deflater::putLiteral(int symbol) {
  if (symbol < 144) return putCode(0x30 + symbol, 8);
  if (symbol < 256) return putCode(0x190 + symbol - 144, 9);
  if (symbol < 280) return putCode(symbol - 256, 7);
  putCode(0xC0 + symbol - 280, 8);
}

void Deflater::putMatch(size_t length, size_t distance) {
  const int lengthCode = codeFor(lengthCodes, length), distanceCode = codeFor(distanceCodes, distance);
  putLiteral(257 + lengthCode);
  putBits(static_cast<uint32_t>(length - lengthCodes[lengthCode].base), lengthCodes[lengthCode].extraBits);
  putCode(static_cast<uint32_t>(distanceCode), 5);
  putBits(static_cast<uint32_t>(distance - distanceCodes[distanceCode].base), distanceCodes[distanceCode].extraBits);
}

void Deflater::flushOutput() {
  if (outputLength > 0 && !hasFailed) hasFailed = !sink(output.get(), outputLength);
  outputLength = 0;
}

bool Deflater::finish() {
  compress(true);
  putLiteral(256);
  if (bitCount > 0) putBits(0, 8 - bitCount);
  for (const uint32_t half : {sumB, sumA}) {
    putBits(half >> 8, 8);
    putBits(half & 0xFF, 8);
  }
  flushOutput();
  return !hasFailed;
}

}  // namespace cyborg
