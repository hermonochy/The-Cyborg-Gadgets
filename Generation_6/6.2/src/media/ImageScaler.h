#pragma once

#include "../core/Memory.h"

namespace cyborg {

// Makes a copy of an RGB565 picture at another size, turned clockwise by a multiple of 90 degrees. Every source pixel
// counts when shrinking, so fine detail turns grey instead of flickering. The target size is after turning.
HeapArray<uint16_t> resizeImage(const uint16_t* source, int sourceWidth, int sourceHeight, int clockwiseDegrees, int targetWidth, int targetHeight);

}  // namespace cyborg
