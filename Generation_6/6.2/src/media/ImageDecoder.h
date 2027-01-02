#pragma once

#include <atomic>
#include <string>

#include "../core/Memory.h"
#include "../services/FileService.h"
#include "AnimatedImage.h"
#include "ByteSource.h"

namespace cyborg {

enum class ImageError : uint8_t { None, NotFound, Unsupported, Damaged, TooLarge, NoMemory, Cancelled };
const char* describe(ImageError error);

struct DecodedImage {
  HeapArray<uint16_t> pixels;  // RGB565
  int width = 0;
  int height = 0;
  int sourceWidth = 0;
  int sourceHeight = 0;
  int clockwiseDegrees = 0;  // From the camera's orientation tag.
  bool isPreview = false;    // A progressive JPEG so large that not all of its detail fits in memory.
  bool isAnimated = false;   // This is the first frame; openAnimation() plays them all.
};

extern const char* const supportedImageExtensions[];  // Ends with nullptr.

struct ImageOptions {
  size_t maximumPixels = 1600000;
  uint16_t background = 0;  // RGB565, shows through transparent parts.
  // Drawings made of shapes (SVG) can be made at any size. They need 30 KB of stack, so only those who ask get them.
  int drawingWidth = 0, drawingHeight = 0;
  uint32_t foreground = 0;  // 0xRRGGBB, for what has no colour of its own.
};

// Decodes JPEG, PNG, BMP, GIF and WebP to at most maximumPixels, shrinking by whole factors while it reads so that the
// full-size picture never has to fit in memory. The format comes from the contents, not the extension.
ImageError decodeImage(ByteSource& source, DecodedImage& image, const std::atomic<bool>& cancelled, const ImageOptions& options = {});
ImageError decodeImage(FileService& files, const std::string& path, DecodedImage& image, const std::atomic<bool>& cancelled,
                       size_t maximumPixels = ImageOptions().maximumPixels);

// For pictures that move. Null for everything else.
std::unique_ptr<AnimatedImage> openAnimation(ByteSource& source, const AnimationOptions& options = {});

}  // namespace cyborg
