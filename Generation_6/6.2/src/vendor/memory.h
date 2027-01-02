// Memory for the decoders in this folder. They work on pictures and sound, which belong in PSRAM.
#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

void* vendorAllocate(size_t bytes);
void* vendorAllocateCleared(size_t count, size_t bytes);
void* vendorReallocate(void* memory, size_t bytes);
void* vendorAllocateFast(size_t bytes);  // Internal RAM when there is some, for small tables in constant use.
void vendorFree(void* memory);

#ifdef __cplusplus
}
#endif
