#pragma once

#include <cstddef>
#include <cstdint>

namespace cyborg {

// What the first bytes of a JPEG picture say about how it should look.
struct JpegHeader {
  int width = 0;
  int height = 0;
  double pixelAspect = 1;    // Width of one pixel divided by its height.
  int clockwiseDegrees = 0;  // From the camera's orientation tag.
  bool isValid() const { return width > 0 && height > 0; }
};

JpegHeader readJpegHeader(const uint8_t* data, size_t length);
int degreesFromExif(const uint8_t* tiff, size_t length);

}  // namespace cyborg
