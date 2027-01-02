#pragma once

#include <atomic>
#include <string_view>

#include "ImageDecoder.h"

namespace cyborg {

// Drawings made of shapes: the logos, icons and formulas of web pages. Knows shapes, groups, copies, colour gradients,
// simple style sheets and clipping, but no text, filters or movement.
bool looksLikeSvg(std::string_view text);
bool readSvgSize(std::string_view text, int& width, int& height);
ImageError decodeSvg(std::string_view text, int width, int height, const ImageOptions& options, DecodedImage& image, const std::atomic<bool>& cancelled);

}  // namespace cyborg
