#include "../memory.h"

#define PLM_NO_STDIO
#define PLM_MALLOC(bytes) vendorAllocate(bytes)
#define PLM_FREE(memory) vendorFree(memory)
#define PLM_REALLOC(memory, bytes) vendorReallocate(memory, bytes)
#define PL_MPEG_IMPLEMENTATION
#include "pl_mpeg.h"

plm_frame_t* plm_video_decode_packet(plm_video_t* video, uint8_t* data, size_t length) {
  static uint8_t next_picture[8] = {0, 0, 1, PLM_START_PICTURE};
  plm_buffer_write(video->buffer, data, length);
  plm_buffer_write(video->buffer, next_picture, sizeof(next_picture));
  video->start_code = -1;
  plm_frame_t* frame = plm_video_decode(video);
  video->buffer->bit_index = video->buffer->length << 3;
  return frame;
}
int plm_video_get_picture_type(plm_video_t* video) { return video->picture_type; }
