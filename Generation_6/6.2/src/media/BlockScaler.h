#pragma once

#include <cstdint>
#include <vector>

namespace cyborg {

struct FittedSize {
  int width;
  int height;
};
// The largest size with the source's proportions inside the bounds. Both sides are even, as the panel requires.
FittedSize fitInside(int sourceWidth, int sourceHeight, int boundsWidth, int boundsHeight);

enum class PictureFit : uint8_t {
  Fit,       // All of the picture, with empty bars where the shapes differ.
  Fill,      // No bars; the edges that do not fit are cut off.
  Original,  // One source line per screen line, cut off where it is larger than the screen.
};

// Where a picture lands on the screen. It is first scaled as a whole, always in proportion, and then cut to size.
struct Placement {
  FittedSize scaled{0, 0};
  int cropX = 0;
  int cropY = 0;
  FittedSize shown{0, 0};
};
// The picture's size is the one it is meant to be seen at, which differs from its pixel count when pixels are not square.
Placement placePicture(double pictureWidth, double pictureHeight, int boundsWidth, int boundsHeight, PictureFit fit);

// Places blocks of decoded RGB565 pixels into a frame of another size, one block at a time, so scaling needs
// no intermediate copy of the picture. Uses the nearest pixel, which is quick enough for video.
class BlockScaler {
 public:
  // The placement counts in the upright picture, after turning.
  void configure(int sourceWidth, int sourceHeight, int clockwiseDegrees, const Placement& placement);
  bool usesRow(int y) const { return y >= 0 && y < static_cast<int>(rowSpans.size()) && rowSpans[static_cast<size_t>(y)].from < rowSpans[static_cast<size_t>(y)].to; }
  void place(const uint16_t* block, int x, int y, int width, int height, int stride, uint16_t* frame) const;

 private:
  struct Span {
    uint16_t from, to;  // Target lines drawn from one source line; empty when it is cut off or skipped.
  };
  static std::vector<Span> spans(int source, int scaled, int crop, int shown, bool isReversed);

  int targetWidth = 0;
  bool isSideways = false;
  bool isDirect = false;
  std::vector<Span> columnSpans;
  std::vector<Span> rowSpans;
};

}  // namespace cyborg
