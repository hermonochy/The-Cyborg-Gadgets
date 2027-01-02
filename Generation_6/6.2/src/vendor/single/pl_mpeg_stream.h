// pl_mpeg fed with one whole picture at a time. The library decodes a picture only once it has seen the start of the
// next, so each is followed by an empty one.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "pl_mpeg.h"

#ifdef __cplusplus
extern "C" {
#endif

plm_frame_t* plm_video_decode_packet(plm_video_t* video, uint8_t* data, size_t length);
int plm_video_get_picture_type(plm_video_t* video);  // 1 I, 2 P, 3 B

#ifdef __cplusplus
}
#endif
