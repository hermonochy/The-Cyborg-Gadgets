// How CyborgOS builds libwebp: decoder and animations only, no threads, no processor-specific code.
#pragma once

#include <stdlib.h>
#include <string.h>

#include "../memory.h"

#define WEBP_DISABLE_STATS
#undef __SSE2__  // The PC tests use the same portable code as the watch.
#undef __SSE4_1__
#undef __AVX2__
#define WEBP_SWAP_16BIT_CSP 1  // RGB565 in the byte order of the processor.

#define malloc(bytes) vendorAllocate(bytes)
#define calloc(count, bytes) vendorAllocateCleared(count, bytes)
#define free(memory) vendorFree(memory)
