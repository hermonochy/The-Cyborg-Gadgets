#include "memory.h"

#include <esp_heap_caps.h>

void* vendorAllocate(size_t bytes) { return heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM); }
void* vendorAllocateCleared(size_t count, size_t bytes) { return heap_caps_calloc(count, bytes, MALLOC_CAP_SPIRAM); }
void* vendorReallocate(void* memory, size_t bytes) { return heap_caps_realloc(memory, bytes, MALLOC_CAP_SPIRAM); }
void* vendorAllocateFast(size_t bytes) { return heap_caps_malloc_prefer(bytes, 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT, MALLOC_CAP_SPIRAM); }
void vendorFree(void* memory) { heap_caps_free(memory); }
