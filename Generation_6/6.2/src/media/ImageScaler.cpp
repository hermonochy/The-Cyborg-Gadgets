#include "ImageScaler.h"

#include <algorithm>

#include "../core/Rtos.h"

namespace cyborg {

HeapArray<uint16_t> resizeImage(const uint16_t* source, int sourceWidth, int sourceHeight, int clockwiseDegrees, int targetWidth, int targetHeight) {
  HeapArray<uint16_t> result = allocateLarge<uint16_t>(static_cast<size_t>(targetWidth) * targetHeight);
  if (!result) return result;
  const bool isSideways = clockwiseDegrees % 180 != 0;
  const int turnedWidth = isSideways ? sourceHeight : sourceWidth, turnedHeight = isSideways ? sourceWidth : sourceHeight;
  // A pixel of the turned picture, addressed in the original.
  const auto pixelAt = [&](int x, int y) {
    switch (clockwiseDegrees % 360) {
      case 90:
        return source[static_cast<size_t>(sourceHeight - 1 - x) * sourceWidth + y];
      case 180:
        return source[static_cast<size_t>(sourceHeight - 1 - y) * sourceWidth + sourceWidth - 1 - x];
      case 270:
        return source[static_cast<size_t>(x) * sourceWidth + sourceWidth - 1 - y];
      default:
        return source[static_cast<size_t>(y) * sourceWidth + x];
    }
  };
  for (int y = 0; y < targetHeight; ++y) {
    breathe();
    const int top = static_cast<int>(static_cast<int64_t>(y) * turnedHeight / targetHeight);
    const int bottom = std::max(top + 1, static_cast<int>(static_cast<int64_t>(y + 1) * turnedHeight / targetHeight));
    for (int x = 0; x < targetWidth; ++x) {
      const int left = static_cast<int>(static_cast<int64_t>(x) * turnedWidth / targetWidth);
      const int right = std::max(left + 1, static_cast<int>(static_cast<int64_t>(x + 1) * turnedWidth / targetWidth));
      uint32_t red = 0, green = 0, blue = 0;
      for (int row = top; row < bottom; ++row) {
        for (int column = left; column < right; ++column) {
          const uint16_t pixel = pixelAt(column, row);
          red += pixel >> 11;
          green += pixel >> 5 & 63;
          blue += pixel & 31;
        }
      }
      const uint32_t count = static_cast<uint32_t>((bottom - top) * (right - left)), half = count / 2;
      result[static_cast<size_t>(y) * targetWidth + x] =
          static_cast<uint16_t>((red + half) / count << 11 | (green + half) / count << 5 | (blue + half) / count);
    }
  }
  return result;
}

}  // namespace cyborg
