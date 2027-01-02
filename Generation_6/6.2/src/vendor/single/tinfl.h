// The decompressor of miniz with a 32 KB window that the caller provides.
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { tinfl_window = 32768, tinfl_done = 0, tinfl_needs_input = 1, tinfl_has_output = 2 };  // Negative results are errors.

void* tinfl_create(void);  // Free it with vendorFree().
int tinfl_run(void* state, const uint8_t* input, size_t* input_length, uint8_t* window, size_t position, size_t* output_length, int has_more, int has_zlib_header);

#ifdef __cplusplus
}
#endif
