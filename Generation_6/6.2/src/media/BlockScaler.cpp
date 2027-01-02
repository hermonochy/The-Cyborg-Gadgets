#include "BlockScaler.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace cyborg {

namespace {

int evenAtLeast2(double value) { return std::max(2, static_cast<int>(value) & ~1); }

}  // namespace

FittedSize fitInside(int sourceWidth, int sourceHeight, int boundsWidth, int boundsHeight) {
  FittedSize size{boundsWidth, static_cast<int>(static_cast<int64_t>(sourceHeight) * boundsWidth / sourceWidth)};
  if (size.height > boundsHeight) size = {static_cast<int>(static_cast<int64_t>(sourceWidth) * boundsHeight / sourceHeight), boundsHeight};
  return {std::max(2, size.width & ~1), std::max(2, size.height & ~1)};
}

Placement placePicture(double pictureWidth, double pictureHeight, int boundsWidth, int boundsHeight, PictureFit fit) {
  const double across = boundsWidth / pictureWidth, down = boundsHeight / pictureHeight;
  const double scale = fit == PictureFit::Fit ? std::min(across, down) : fit == PictureFit::Fill ? std::max(across, down) : 1.0;
  Placement placement;
  // The small addition keeps an exact fit from being rounded down by one pair of lines.
  placement.scaled = {evenAtLeast2(pictureWidth * scale + 0.5), evenAtLeast2(pictureHeight * scale + 0.5)};
  placement.shown = {std::min(placement.scaled.width, boundsWidth & ~1), std::min(placement.scaled.height, boundsHeight & ~1)};
  placement.cropX = (placement.scaled.width - placement.shown.width) / 2;
  placement.cropY = (placement.scaled.height - placement.shown.height) / 2;
  return placement;
}

std::vector<BlockScaler::Span> BlockScaler::spans(int source, int scaled, int crop, int shown, bool isReversed) {
  const auto start = [&](int line) { return static_cast<int>((static_cast<int64_t>(line) * scaled + source - 1) / source); };
  std::vector<Span> result(source);
  for (int line = 0; line < source; ++line) {
    int from = start(line), to = start(line + 1);
    if (isReversed) {
      const int mirrored = scaled - to;
      to = scaled - from;
      from = mirrored;
    }
    result[line] = {static_cast<uint16_t>(std::clamp(from - crop, 0, shown)), static_cast<uint16_t>(std::clamp(to - crop, 0, shown))};
  }
  return result;
}

void BlockScaler::configure(int sourceWidth, int sourceHeight, int clockwiseDegrees, const Placement& placement) {
  isSideways = clockwiseDegrees % 180 != 0;
  targetWidth = placement.shown.width;
  const bool columnsReversed = clockwiseDegrees == 180 || clockwiseDegrees == 270, rowsReversed = clockwiseDegrees == 90 || clockwiseDegrees == 180;
  const Placement& p = placement;
  columnSpans = isSideways ? spans(sourceWidth, p.scaled.height, p.cropY, p.shown.height, columnsReversed)
                           : spans(sourceWidth, p.scaled.width, p.cropX, p.shown.width, columnsReversed);
  rowSpans = isSideways ? spans(sourceHeight, p.scaled.width, p.cropX, p.shown.width, rowsReversed)
                        : spans(sourceHeight, p.scaled.height, p.cropY, p.shown.height, rowsReversed);
  isDirect = clockwiseDegrees == 0 && sourceWidth == p.shown.width && p.scaled.width == p.shown.width && sourceHeight == p.shown.height &&
             p.scaled.height == p.shown.height;
}

void BlockScaler::place(const uint16_t* block, int x, int y, int width, int height, int stride, uint16_t* frame) const {
  width = std::min(width, static_cast<int>(columnSpans.size()) - x);
  height = std::min(height, static_cast<int>(rowSpans.size()) - y);
  if (width <= 0 || height <= 0 || x < 0 || y < 0) return;
  const Span* columns = columnSpans.data() + x;
  for (int row = 0; row < height; ++row) {
    const uint16_t* source = block + row * stride;
    if (isDirect) {
      std::memcpy(frame + (y + row) * targetWidth + x, source, width * sizeof(uint16_t));
      continue;
    }
    const Span across = rowSpans[y + row];
    const int leftmost = std::min(columns[0].from, columns[width - 1].from), rightmost = std::max(columns[0].to, columns[width - 1].to);
    for (int line = across.from; line < across.to; ++line) {
      if (isSideways) {
        for (int offset = 0; offset < width; ++offset) {
          for (int target = columns[offset].from; target < columns[offset].to; ++target) frame[target * targetWidth + line] = source[offset];
        }
      } else {
        uint16_t* target = frame + line * targetWidth;
        if (line > across.from) {  // The same again when the picture is enlarged.
          std::memcpy(target + leftmost, target - targetWidth + leftmost, (rightmost - leftmost) * sizeof(uint16_t));
          continue;
        }
        for (int offset = 0; offset < width; ++offset) {
          for (int column = columns[offset].from; column < columns[offset].to; ++column) target[column] = source[offset];
        }
      }
    }
  }
}

}  // namespace cyborg
