#pragma once

#include <atomic>
#include <functional>
#include <memory>

#include "ByteSource.h"
#include "ImageDecoder.h"

namespace cyborg {

struct JpegInfo {
  int width = 0, height = 0;
  int components = 0;          // 1: grey, 3: red, green and blue, 4: cyan, magenta, yellow and black.
  bool isProgressive = false;
  bool hasInvertedInk = false;  // Adobe's programs write 255 where there is no ink.
  bool isCommon = false;        // The fast decoder can read it, too.
  int clockwiseDegrees = 0;     // From the camera's orientation tag.
};

// Reads the JPEG pictures that the fast decoder leaves out: progressive ones, those made of inks, those without the usual
// colour transform and those with odd sampling. A picture can be made at a half, a quarter or an eighth of its size, and
// then only the coefficients that this size needs are kept. Progressive pictures arrive as several passes over the whole
// picture, so all of them have to stay in memory until the end; others need only one row of blocks.
class JpegReader {
 public:
  // Hints come from a PDF file: the height when the picture leaves it out, and whether it holds a colour transform (-1: unknown).
  JpegReader(ByteSource& source, const std::atomic<bool>& cancelled, int heightHint = 0, int transformHint = -1);
  ~JpegReader();

  ImageError begin();  // Reads up to the size of the picture.
  const JpegInfo& info() const;

  // Hands over each finished row, with as many bytes for a pixel as there are components. False from accept() stops.
  // scale is 1, 2, 4 or 8. After NoMemory another scale may be tried.
  using Accept = std::function<bool(int y, const uint8_t* samples)>;
  ImageError decode(int scale, const Accept& accept);
  static int scaled(int side, int scale) { return (side + scale - 1) / scale; }

 private:
  class Decoder;
  std::unique_ptr<Decoder> decoder;
};

// To RGB565, at the largest scale that fits. The reader has read the beginning.
ImageError decodeJpegWith(JpegReader& reader, DecodedImage& image, const std::atomic<bool>& cancelled, size_t maximumPixels);

}  // namespace cyborg
