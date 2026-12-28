#pragma once

#include <algorithm>
#include <atomic>
#include <cstring>

#include "../core/Memory.h"

namespace cyborg {

// Lock-free for exactly one writing task and one reading task. Capacity must be a power of two.
template <typename T>
class RingBuffer {
 public:
  bool allocate(size_t elements) {
    storage = allocateLarge<T>(elements);
    capacity = storage ? elements : 0;
    clear();
    return storage != nullptr;
  }

  // Only while neither task is using the buffer.
  void clear() { readIndex = writeIndex = 0; }

  size_t available() const { return writeIndex.load(std::memory_order_acquire) - readIndex.load(std::memory_order_acquire); }
  size_t space() const { return capacity - available(); }

  size_t write(const T* data, size_t count) {
    count = std::min(count, space());
    const size_t position = writeIndex.load(std::memory_order_relaxed);
    const size_t offset = position & (capacity - 1);
    const size_t first = std::min(count, capacity - offset);
    std::memcpy(storage.get() + offset, data, first * sizeof(T));
    std::memcpy(storage.get(), data + first, (count - first) * sizeof(T));
    writeIndex.store(position + count, std::memory_order_release);
    return count;
  }

  size_t read(T* data, size_t count) {
    count = std::min(count, available());
    const size_t position = readIndex.load(std::memory_order_relaxed);
    const size_t offset = position & (capacity - 1);
    const size_t first = std::min(count, capacity - offset);
    std::memcpy(data, storage.get() + offset, first * sizeof(T));
    std::memcpy(data + first, storage.get(), (count - first) * sizeof(T));
    readIndex.store(position + count, std::memory_order_release);
    return count;
  }

  // Drops everything unread. Call from the reading task.
  void discard() { readIndex.store(writeIndex.load(std::memory_order_acquire), std::memory_order_release); }

 private:
  HeapArray<T> storage;
  size_t capacity = 0;
  std::atomic<size_t> readIndex{0};
  std::atomic<size_t> writeIndex{0};
};

}  // namespace cyborg
