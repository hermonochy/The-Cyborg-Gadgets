#include "PixelRotation.h"

#include <cstring>
#include <utility>

namespace cyborg {

namespace {

inline uint16_t swapped(uint16_t pixel) { return static_cast<uint16_t>(pixel << 8 | pixel >> 8); }

}  // namespace

PixelArea toPanel(const PixelArea& area, ScreenOrientation orientation, int panelWidth, int panelHeight) {
  switch (orientation) {
    case ScreenOrientation::LeftEdgeUp:
      return {area.y, panelHeight - area.x - area.width, area.height, area.width};
    case ScreenOrientation::UpsideDown:
      return {panelWidth - area.x - area.width, panelHeight - area.y - area.height, area.width, area.height};
    case ScreenOrientation::RightEdgeUp:
      return {panelWidth - area.y - area.height, area.x, area.height, area.width};
    case ScreenOrientation::Portrait:
      break;
  }
  return area;
}

void turnPixels(const uint16_t* source, int width, int height, int stride, ScreenOrientation orientation, uint16_t* target) {
  switch (orientation) {
    case ScreenOrientation::Portrait:
      for (int y = 0; y < height; ++y) {
        const uint16_t* row = source + static_cast<long>(y) * stride;
        for (int x = 0; x < width; ++x) *target++ = swapped(row[x]);
      }
      break;
    case ScreenOrientation::UpsideDown: {
      // From both ends at once, so that it also works in place.
      const int count = width * height;
      const auto at = [&](int index) -> const uint16_t& { return source[static_cast<long>(index / width) * stride + index % width]; };
      for (int first = 0, last = count - 1; first <= last; ++first, --last) {
        const uint16_t head = swapped(at(first)), tail = swapped(at(last));
        target[first] = tail;
        target[last] = head;
      }
      break;
    }
    case ScreenOrientation::LeftEdgeUp:
      // Panel rows are picture columns, last one first.
      for (int column = width - 1; column >= 0; --column) {
        const uint16_t* pixel = source + column;
        for (int y = 0; y < height; ++y, pixel += stride) *target++ = swapped(*pixel);
      }
      break;
    case ScreenOrientation::RightEdgeUp:
      for (int column = 0; column < width; ++column) {
        const uint16_t* pixel = source + static_cast<long>(height - 1) * stride + column;
        for (int y = 0; y < height; ++y, pixel -= stride) *target++ = swapped(*pixel);
      }
      break;
  }
}

void turnFrameRows(const ScreenFrame& frame, int firstPanelRow, int rowCount, int panelWidth, int panelHeight, uint16_t* target) {
  const long width = frame.width;
  for (int panelRow = firstPanelRow; panelRow < firstPanelRow + rowCount; ++panelRow, target += panelWidth) {
    if (frame.scale == 2 && panelRow % 2 == 1 && panelRow > firstPanelRow) {
      std::memcpy(target, target - panelWidth, static_cast<size_t>(panelWidth) * sizeof(uint16_t));
      continue;
    }
    // Where the row starts in the picture, and how far apart its pixels are there.
    const uint16_t* source = frame.pixels;
    long step = 1;
    switch (frame.orientation) {
      case ScreenOrientation::Portrait:
        source += panelRow / frame.scale * width;
        break;
      case ScreenOrientation::UpsideDown:
        source += (panelHeight - 1 - panelRow) / frame.scale * width + width - 1;
        step = -1;
        break;
      case ScreenOrientation::LeftEdgeUp:
        source += (panelHeight - 1 - panelRow) / frame.scale;
        step = width;
        break;
      case ScreenOrientation::RightEdgeUp:
        source += static_cast<long>(frame.height - 1) * width + panelRow / frame.scale;
        step = -width;
        break;
    }
    if (frame.scale == 2) {
      for (int x = 0; x < panelWidth; x += 2, source += step) target[x] = target[x + 1] = swapped(*source);
    } else {
      for (int x = 0; x < panelWidth; ++x, source += step) target[x] = swapped(*source);
    }
  }
}

}  // namespace cyborg
