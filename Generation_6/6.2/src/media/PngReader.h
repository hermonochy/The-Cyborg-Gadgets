#pragma once

#include <atomic>

#include "ByteSource.h"
#include "ImageDecoder.h"

namespace cyborg {

// Any PNG picture, also interlaced ones, those with 16 bits for each colour and very wide ones. Slower than the library.
ImageError decodeAnyPng(ByteSource& source, DecodedImage& image, const std::atomic<bool>& cancelled, size_t maximumPixels, uint16_t background);

}  // namespace cyborg
