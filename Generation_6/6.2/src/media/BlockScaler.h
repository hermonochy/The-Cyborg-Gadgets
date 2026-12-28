#pragma once

#include <cstdint>
#include <vector>

namespace cyborg {

// Places blocks of decoded RGB565 pixels into a frame of another size, one block at a time, so scaling needs
// no intermediate copy of the picture. Uses the nearest pixel, which is quick enough for video.
class BlockScaler {
 public:
  void configure(int sourceWidth, int sourceHeight, int targetWidth, int targetHeight, bool quarterTurn);
  void place(const uint16_t* block, int x, int y, int width, int height, int stride, uint16_t* frame) const;

 private:
  int targetWidth = 0;
  int targetHeight = 0;
  bool turned = false;
  bool isDirect = false;
  std::vector<uint16_t> firstColumnFor;  // First target column drawn from each source column.
  std::vector<uint16_t> firstRowFor;
};

struct FittedSize {
  int width;
  int height;
};
// The largest size with the source's proportions inside the bounds. Both sides are even, as the panel requires.
FittedSize fitInside(int sourceWidth, int sourceHeight, int boundsWidth, int boundsHeight);

}  // namespace cyborg
