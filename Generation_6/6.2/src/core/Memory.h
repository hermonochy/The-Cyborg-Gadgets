#pragma once

#include <esp_heap_caps.h>

#include <cstddef>
#include <memory>
#include <new>
#include <vector>

namespace cyborg {

struct HeapDeleter {
  void operator()(void* memory) const { heap_caps_free(memory); }
};

template <typename T>
using HeapArray = std::unique_ptr<T[], HeapDeleter>;

// Both return an empty pointer on failure instead of throwing.
template <typename T>
HeapArray<T> allocateLarge(size_t count) {
  return HeapArray<T>(static_cast<T*>(heap_caps_aligned_alloc(16, count * sizeof(T), MALLOC_CAP_SPIRAM)));
}

template <typename T>
HeapArray<T> allocateFast(size_t count) {
  return HeapArray<T>(static_cast<T*>(heap_caps_aligned_alloc(16, count * sizeof(T), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)));
}

template <typename T>
struct LargeAllocator {
  using value_type = T;
  LargeAllocator() = default;
  template <typename U>
  LargeAllocator(const LargeAllocator<U>&) {}

  T* allocate(size_t count) {
    void* memory = heap_caps_malloc(count * sizeof(T), MALLOC_CAP_SPIRAM);
    if (!memory) throw std::bad_alloc();
    return static_cast<T*>(memory);
  }
  void deallocate(T* memory, size_t) { heap_caps_free(memory); }

  template <typename U>
  bool operator==(const LargeAllocator<U>&) const {
    return true;
  }
  template <typename U>
  bool operator!=(const LargeAllocator<U>&) const {
    return false;
  }
};

template <typename T>
using LargeVector = std::vector<T, LargeAllocator<T>>;

}  // namespace cyborg
