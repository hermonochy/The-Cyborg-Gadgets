#pragma once

#include <atomic>
#include <string>

#include "../core/Memory.h"
#include "../services/FileService.h"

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
  bool isPreview = false;    // A progressive JPEG, of which only an eighth of the detail can be decoded.
};

extern const char* const supportedImageExtensions[];  // Ends with nullptr.

// Decodes JPEG, PNG and BMP to at most maximumPixels, shrinking by whole factors while it reads so that the
// full-size picture never has to fit in memory. The format comes from the contents, not the extension.
ImageError decodeImage(FileService& files, const std::string& path, DecodedImage& image, const std::atomic<bool>& cancelled,
                       size_t maximumPixels = 1600000);

}  // namespace cyborg
