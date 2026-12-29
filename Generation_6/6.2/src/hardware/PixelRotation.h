#pragma once

#include <cstdint>

namespace cyborg {

// Which edge of the watch is up. The numbers equal LVGL's display rotations.
enum class ScreenOrientation : uint8_t { Portrait, LeftEdgeUp, UpsideDown, RightEdgeUp };

inline constexpr bool isLandscape(ScreenOrientation orientation) { return static_cast<int>(orientation) % 2 == 1; }

struct PixelArea {
  int x, y, width, height;
};

// Where an area of the turned picture lies on the panel, whose own pixels never turn.
PixelArea toPanel(const PixelArea& area, ScreenOrientation orientation, int panelWidth, int panelHeight);

// Copies a block of RGB565 pixels for the panel: turned, and with the bytes of every pixel swapped, as its bus wants
// them. The target holds height * width pixels, tightly packed. For Portrait and UpsideDown it may be the source.
void turnPixels(const uint16_t* source, int width, int height, int stride, ScreenOrientation orientation, uint16_t* target);

// A whole picture that a game has drawn itself. At scale 2 it has half the width and height of the screen.
struct ScreenFrame {
  const uint16_t* pixels = nullptr;
  int width = 0;
  int height = 0;
  int scale = 1;
  ScreenOrientation orientation = ScreenOrientation::Portrait;
};

// Prepares some rows of the panel from such a picture: turned, enlarged and with swapped bytes, in a single pass.
void turnFrameRows(const ScreenFrame& frame, int firstPanelRow, int rowCount, int panelWidth, int panelHeight, uint16_t* target);

}  // namespace cyborg
