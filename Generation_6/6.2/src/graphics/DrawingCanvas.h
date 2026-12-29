#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>

#include "../core/Memory.h"

namespace cyborg {

struct PixelRect {
  int left = 0, top = 0, right = 0, bottom = 0;  // Right and bottom are just outside.
  bool isEmpty() const { return left >= right || top >= bottom; }
  int width() const { return right - left; }
  int height() const { return bottom - top; }
  void include(const PixelRect& other);
  void clip(int width, int height);
};

enum class DrawingTool : uint8_t { Brush, Eraser, Line, Rectangle, Ellipse, Fill, Picker, Move };

struct Brush {
  uint16_t color = 0xFFFF;   // RGB565
  float diameter = 8;
  bool fillsShapes = false;
};

// The picture behind the Drawing Pad: smooth strokes, shapes, filling, undo and redo.
//
// Three layers make anti-aliased strokes exact. "base" is the picture before the current stroke, "mask" how much of
// each pixel the stroke covers so far, and the visible picture is always blended afresh from the two. Overlapping
// parts of one stroke therefore never get darker, and shapes can be dragged into size without leaving traces.
class DrawingCanvas {
 public:
  static constexpr size_t largestPixels = 800000;   // About 1030 x 776. Three layers of it need 4 MB of PSRAM.
  static constexpr size_t historyBytes = 1536 * 1024;
  static constexpr size_t historySteps = 60;

  bool create(int width, int height, uint16_t background);
  bool adopt(HeapArray<uint16_t> pixels, int width, int height);  // An existing picture.

  int width() const { return columns; }
  int height() const { return rows; }
  const uint16_t* pixels() const { return picture.get(); }
  uint16_t pixelAt(int x, int y) const;
  uint16_t background() const { return paper; }
  void setBackground(uint16_t color);  // Repaints everything that still shows the old background.

  // A stroke or shape follows the finger from begin() to finish(). Each call returns the area that changed.
  PixelRect begin(DrawingTool tool, const Brush& brush, float x, float y);
  PixelRect extend(float x, float y);
  PixelRect finish();
  void cancel();
  bool isDrawing() const { return drawing; }

  PixelRect fill(int x, int y, uint16_t color);
  PixelRect clear();

  bool canUndo() const { return position > 0; }
  bool canRedo() const { return position < history.size(); }
  PixelRect undo();
  PixelRect redo();
  size_t historySize() const { return historyLength; }

  bool isModified() const { return modified; }
  void markSaved() { modified = false; }
  void markModified() { modified = true; }

 private:
  // The pixels of an area before a change, or after it once the change has been undone. Runs of equal pixels are
  // stored once, so a stroke usually takes a few kilobytes.
  struct Step {
    PixelRect area;
    HeapArray<uint16_t> packed;
    size_t length = 0;
    uint16_t paper = 0;
  };

  static Step pack(const uint16_t* source, int stride, const PixelRect& area);
  static void unpack(const Step& step, uint16_t* target, int stride);

  PixelRect stampSegment(float fromX, float fromY, float toX, float toY);
  PixelRect stampCurve(float controlX, float controlY, float toX, float toY);
  void cover(int x, int y, float amount);
  PixelRect drawShape(float x, float y);
  void restore(const PixelRect& area);
  void softenFill(PixelRect& area, uint16_t target, uint16_t color);
  void remember(const PixelRect& area);  // Puts the difference between base and picture into the history.
  PixelRect exchange(size_t index);

  HeapArray<uint16_t> picture;
  HeapArray<uint16_t> base;
  HeapArray<uint8_t> mask;
  int columns = 0;
  int rows = 0;
  uint16_t paper = 0;

  bool drawing = false;
  DrawingTool tool = DrawingTool::Brush;
  Brush brush;
  uint16_t strokeColor = 0;
  float startX = 0, startY = 0, lastX = 0, lastY = 0, middleX = 0, middleY = 0;
  PixelRect touched;   // By the whole stroke.
  PixelRect shapeArea;

  std::deque<Step> history;  // Steps before "position" can be undone, the rest redone.
  size_t position = 0;
  size_t historyLength = 0;
  bool modified = false;
};

}  // namespace cyborg
