#pragma once

#include <cstddef>
#include <cstdint>

#include "AudioDecoder.h"

namespace cyborg {

// Title and artist from the comment block that FLAC, Vorbis and Opus files share.
void readVorbisComments(const uint8_t* data, size_t length, AudioInfo& info);

}  // namespace cyborg
