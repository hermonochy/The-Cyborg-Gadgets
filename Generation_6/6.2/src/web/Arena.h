#pragma once

#include <cstring>
#include <memory>
#include <new>
#include <string_view>
#include <vector>

#include "../core/Memory.h"

namespace cyborg::web {

// A list that grows in blocks, so that nothing already in it ever moves. Freed as a whole.
template <typename T, size_t blockBits = 9>
class Arena {
 public:
  uint32_t add(const T& item) {
    if (count == blocks.size() << blockBits) {
      blocks.push_back(allocateLarge<T>(size_t{1} << blockBits));
      if (!blocks.back()) {
        blocks.pop_back();
        throw std::bad_alloc();
      }
    }
    const uint32_t index = count++;
    new (&(*this)[index]) T(item);
    return index;
  }
  T& operator[](uint32_t index) { return blocks[index >> blockBits][index & ((1u << blockBits) - 1)]; }
  const T& operator[](uint32_t index) const { return blocks[index >> blockBits][index & ((1u << blockBits) - 1)]; }
  uint32_t size() const { return count; }
  size_t bytes() const { return (blocks.size() << blockBits) * sizeof(T); }
  void clear() {
    blocks.clear();
    count = 0;
  }

 private:
  static_assert(std::is_trivially_destructible_v<T>);
  std::vector<HeapArray<T>> blocks;
  uint32_t count = 0;
};

// Keeps text for as long as the document lives. The views it returns stay valid.
class TextArena {
 public:
  std::string_view store(std::string_view text) {
    if (text.empty()) return {};
    char* target = reserve(text.size());
    std::memcpy(target, text.data(), text.size());
    return {target, text.size()};
  }
  char* reserve(size_t length) {
    if (length > left) {
      const size_t bytes = std::max(length, blockBytes);
      blocks.push_back(allocateLarge<char>(bytes));
      if (!blocks.back()) {
        blocks.pop_back();
        throw std::bad_alloc();
      }
      total += bytes;
      cursor = blocks.back().get();
      left = bytes;
    }
    char* result = cursor;
    cursor += length;
    left -= length;
    return result;
  }
  void giveBack(size_t length) {  // The end of what was reserved last.
    cursor -= length;
    left += length;
  }
  size_t bytes() const { return total; }

 private:
  static constexpr size_t blockBytes = 16 * 1024;
  std::vector<HeapArray<char>> blocks;
  char* cursor = nullptr;
  size_t left = 0;
  size_t total = 0;
};

}  // namespace cyborg::web
