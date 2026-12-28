#include "BlockScaler.h"

#include <algorithm>
#include <cstring>

namespace cyborg {

namespace {

// Entry n is where source line n begins in the target; one extra entry marks the end.
std::vector<uint16_t> lineMap(int source, int target) {
  std::vector<uint16_t> map(source + 1);
  for (int line = 0; line <= source; ++line) map[line] = static_cast<uint16_t>((static_cast<int64_t>(line) * target + source - 1) / source);
  return map;
}

}  // namespace

FittedSize fitInside(int sourceWidth, int sourceHeight, int boundsWidth, int boundsHeight) {
  FittedSize size{boundsWidth, static_cast<int>(static_cast<int64_t>(sourceHeight) * boundsWidth / sourceWidth)};
  if (size.height > boundsHeight) size = {static_cast<int>(static_cast<int64_t>(sourceWidth) * boundsHeight / sourceHeight), boundsHeight};
  return {std::max(2, size.width & ~1), std::max(2, size.height & ~1)};
}

void BlockScaler::configure(int sourceWidth, int sourceHeight, int width, int height, bool quarterTurn) {
  targetWidth = width;
  targetHeight = height;
  turned = quarterTurn;
  isDirect = !quarterTurn && sourceWidth == width && sourceHeight == height;
  firstColumnFor = lineMap(sourceWidth, quarterTurn ? height : width);
  firstRowFor = lineMap(sourceHeight, quarterTurn ? width : height);
}

void BlockScaler::place(const uint16_t* block, int x, int y, int width, int height, int stride, uint16_t* frame) const {
  const int sourceWidth = static_cast<int>(firstColumnFor.size()) - 1, sourceHeight = static_cast<int>(firstRowFor.size()) - 1;
  width = std::min(width, sourceWidth - x);
  height = std::min(height, sourceHeight - y);
  if (width <= 0 || height <= 0 || x < 0 || y < 0) return;

  for (int row = 0; row < height; ++row) {
    const uint16_t* source = block + row * stride;
    if (isDirect) {
      std::memcpy(frame + (y + row) * targetWidth + x, source, width * sizeof(uint16_t));
      continue;
    }
    for (int targetRow = firstRowFor[y + row]; targetRow < firstRowFor[y + row + 1]; ++targetRow) {
      if (turned) {
        // Clockwise: source rows become columns counted from the right.
        const int column = targetWidth - 1 - targetRow;
        for (int offset = 0; offset < width; ++offset) {
          for (int line = firstColumnFor[x + offset]; line < firstColumnFor[x + offset + 1]; ++line) {
            frame[line * targetWidth + column] = source[offset];
          }
        }
      } else {
        uint16_t* target = frame + targetRow * targetWidth;
        for (int offset = 0; offset < width; ++offset) {
          for (int column = firstColumnFor[x + offset]; column < firstColumnFor[x + offset + 1]; ++column) target[column] = source[offset];
        }
      }
    }
  }
}

}  // namespace cyborg
