#define MINIZ_NO_STDIO
#define MINIZ_NO_TIME
#define MINIZ_NO_MALLOC
#define MINIZ_EXPORT
#define tinfl_decompress cyborg_tinfl_decompress
#define tinfl_decompress_mem_to_mem cyborg_tinfl_mem_to_mem
#define tinfl_decompress_mem_to_callback cyborg_tinfl_mem_to_callback

#include "../memory.h"
#include "tinfl.inc.h"
#include "tinfl.h"

void* tinfl_create(void) {
  tinfl_decompressor* state = vendorAllocate(sizeof(tinfl_decompressor));
  if (state) tinfl_init(state);
  return state;
}

int tinfl_run(void* state, const uint8_t* input, size_t* input_length, uint8_t* window, size_t position, size_t* output_length, int has_more, int has_zlib_header) {
  const int flags = (has_more ? TINFL_FLAG_HAS_MORE_INPUT : 0) | (has_zlib_header ? TINFL_FLAG_PARSE_ZLIB_HEADER : 0);
  *output_length = TINFL_LZ_DICT_SIZE - position;
  return cyborg_tinfl_decompress(state, input, input_length, window, window + position, output_length, flags);
}
