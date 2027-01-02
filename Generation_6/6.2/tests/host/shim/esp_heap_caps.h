#pragma once
#include <stddef.h>
#include <stdlib.h>
#define MALLOC_CAP_SPIRAM 1
#define MALLOC_CAP_INTERNAL 2
#define MALLOC_CAP_8BIT 4
#define MALLOC_CAP_DMA 8
#ifdef __cplusplus
extern "C" {
#endif
static inline void* heap_caps_malloc(size_t size, unsigned caps) { (void)caps; return malloc(size); }
static inline void* heap_caps_calloc(size_t count, size_t size, unsigned caps) { (void)caps; return calloc(count, size); }
static inline void* heap_caps_malloc_prefer(size_t size, size_t count, ...) { (void)count; return malloc(size); }
static inline void* heap_caps_realloc(void* memory, size_t size, unsigned caps) { (void)caps; return realloc(memory, size); }
static inline void heap_caps_free(void* memory) { free(memory); }
static inline void* heap_caps_aligned_alloc(size_t alignment, size_t size, unsigned caps) {
  (void)caps;
  return aligned_alloc(alignment, (size + alignment - 1) / alignment * alignment);
}
#ifdef __cplusplus
}
#endif
