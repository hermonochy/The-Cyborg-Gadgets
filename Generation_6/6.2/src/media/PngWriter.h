#pragma once

#include <cstdint>

#include "../services/FileService.h"

namespace cyborg {

// Writes RGB565 pixels as an ordinary 24-bit PNG file.
bool writePng(OpenFile& file, const uint16_t* pixels, int width, int height);

}  // namespace cyborg
