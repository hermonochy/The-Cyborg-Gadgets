// How CyborgOS builds Opus: fixed point, decoder only, working memory from the heap instead of the stack.
#pragma once

#include <stdlib.h>
#include <string.h>

#include "../memory.h"

#define OPUS_BUILD 1
#define FIXED_POINT 1
#define DISABLE_FLOAT_API 1
#define HAVE_LRINT 1
#define HAVE_LRINTF 1
#define NONTHREADSAFE_PSEUDOSTACK 1  // One decoder runs at a time; OpusFrameDecoder sees to it.
#define GLOBAL_STACK_SIZE 120000
#define PACKAGE_VERSION "1.5.2"

#define OVERRIDE_OPUS_ALLOC
#define OVERRIDE_OPUS_ALLOC_SCRATCH
#define OVERRIDE_OPUS_FREE
static inline void* opus_alloc(size_t bytes) { return vendorAllocate(bytes); }
static inline void* opus_alloc_scratch(size_t bytes) { return vendorAllocate(bytes); }
static inline void opus_free(void* memory) { vendorFree(memory); }
