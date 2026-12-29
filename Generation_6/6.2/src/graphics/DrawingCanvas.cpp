#include "DrawingCanvas.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace cyborg {

namespace {

constexpr int fillTolerance = 40;      // Sum of channel differences out of 765; covers the soft edges of strokes.
constexpr size_t longestRun = 0x7FFF;

uint16_t blend(uint16_t below, uint16_t above, uint32_t amount) {
  // Green in the upper half and red and blue in the lower leave room to scale all three at once.
  constexpr uint32_t spread = 0x07E0F81F;
  const uint32_t share = (amount + 4) >> 3;  // 0 to 32
  const uint32_t a = (below | static_cast<uint32_t>(below) << 16) & spread, b = (above | static_cast<uint32_t>(above) << 16) & spread;
  const uint32_t mixed = (a + (((b - a) * share) >> 5)) & spread;
  return static_cast<uint16_t>(mixed | mixed >> 16);
}

int difference(uint16_t a, uint16_t b) {
  return std::abs((a >> 11) - (b >> 11)) * 8 + std::abs((a >> 5 & 63) - (b >> 5 & 63)) * 4 + std::abs((a & 31) - (b & 31)) * 8;
}

}  // namespace

void PixelRect::include(const PixelRect& other) {
  if (other.isEmpty()) return;
  if (isEmpty()) {
    *this = other;
    return;
  }
  left = std::min(left, other.left);
  top = std::min(top, other.top);
  right = std::max(right, other.right);
  bottom = std::max(bottom, other.bottom);
}

void PixelRect::clip(int width, int height) {
  left = std::clamp(left, 0, width);
  top = std::clamp(top, 0, height);
  right = std::clamp(right, 0, width);
  bottom = std::clamp(bottom, 0, height);
}

bool DrawingCanvas::create(int width, int height, uint16_t background) {
  HeapArray<uint16_t> pixels = allocateLarge<uint16_t>(static_cast<size_t>(width) * height);
  if (!pixels) return false;
  std::fill_n(pixels.get(), static_cast<size_t>(width) * height, background);
  if (!adopt(std::move(pixels), width, height)) return false;
  paper = background;
  return true;
}

bool DrawingCanvas::adopt(HeapArray<uint16_t> pixels, int width, int height) {
  const size_t size = static_cast<size_t>(width) * height;
  base = allocateLarge<uint16_t>(size);
  mask = allocateLarge<uint8_t>(size);
  if (!base || !mask || !pixels) return false;
  picture = std::move(pixels);
  std::memcpy(base.get(), picture.get(), size * sizeof(uint16_t));
  std::fill_n(mask.get(), size, uint8_t{0});
  columns = width;
  rows = height;
  paper = 0xFFFF;
  history.clear();
  position = historyLength = 0;
  drawing = modified = false;
  return true;
}

uint16_t DrawingCanvas::pixelAt(int x, int y) const {
  return x >= 0 && y >= 0 && x < columns && y < rows ? picture[static_cast<size_t>(y) * columns + x] : paper;
}

void DrawingCanvas::setBackground(uint16_t color) {
  if (color == paper) return;
  PixelRect changed;
  for (int y = 0; y < rows; ++y) {
    uint16_t* row = picture.get() + static_cast<size_t>(y) * columns;
    for (int x = 0; x < columns; ++x) {
      if (row[x] != paper) continue;
      row[x] = color;
      changed.include({x, y, x + 1, y + 1});
    }
  }
  const uint16_t previous = paper;
  if (changed.isEmpty()) changed = {0, 0, 1, 1};  // Even without a visible change, the choice can be undone.
  remember(changed);
  if (!history.empty()) history.back().paper = previous;
  paper = color;
}

// ---- Strokes ----

PixelRect DrawingCanvas::begin(DrawingTool chosenTool, const Brush& chosenBrush, float x, float y) {
  tool = chosenTool;
  brush = chosenBrush;
  strokeColor = tool == DrawingTool::Eraser ? paper : brush.color;
  drawing = true;
  touched = shapeArea = {};
  startX = lastX = middleX = x;
  startY = lastY = middleY = y;
  const PixelRect area = tool == DrawingTool::Brush || tool == DrawingTool::Eraser ? stampSegment(x, y, x, y) : drawShape(x, y);
  touched.include(area);
  return area;
}

PixelRect DrawingCanvas::extend(float x, float y) {
  if (!drawing) return {};
  PixelRect area;
  if (tool == DrawingTool::Brush || tool == DrawingTool::Eraser) {
    if (std::hypot(x - lastX, y - lastY) < 1) return {};
    // Curves between the middles of the finger's steps turn a polygon of touch points into a smooth line.
    const float nextX = (lastX + x) / 2, nextY = (lastY + y) / 2;
    area = stampCurve(lastX, lastY, nextX, nextY);
    middleX = nextX;
    middleY = nextY;
  } else {
    area = drawShape(x, y);
  }
  lastX = x;
  lastY = y;
  touched.include(area);
  return area;
}

PixelRect DrawingCanvas::finish() {
  if (!drawing) return {};
  PixelRect area;
  if (tool == DrawingTool::Brush || tool == DrawingTool::Eraser) {
    area = stampSegment(middleX, middleY, lastX, lastY);
    touched.include(area);
  }
  drawing = false;
  for (int y = touched.top; y < touched.bottom; ++y) std::fill_n(mask.get() + static_cast<size_t>(y) * columns + touched.left, touched.width(), uint8_t{0});
  remember(touched);
  return area;
}

void DrawingCanvas::cancel() {
  if (!drawing) return;
  drawing = false;
  restore(touched);
}

void DrawingCanvas::cover(int x, int y, float amount) {
  const size_t index = static_cast<size_t>(y) * columns + x;
  const auto coverage = static_cast<uint8_t>(std::min(1.0f, amount) * 255);
  if (coverage <= mask[index]) return;
  mask[index] = coverage;
  picture[index] = coverage == 255 ? strokeColor : blend(base[index], strokeColor, coverage);
}

// A line with round ends: every pixel is covered according to its distance from the middle of the line.
PixelRect DrawingCanvas::stampSegment(float fromX, float fromY, float toX, float toY) {
  const float radius = std::max(0.5f, brush.diameter / 2), reach = radius + 1;
  PixelRect area = {static_cast<int>(std::floor(std::min(fromX, toX) - reach)), static_cast<int>(std::floor(std::min(fromY, toY) - reach)),
                    static_cast<int>(std::ceil(std::max(fromX, toX) + reach)) + 1, static_cast<int>(std::ceil(std::max(fromY, toY) + reach)) + 1};
  area.clip(columns, rows);
  const float dx = toX - fromX, dy = toY - fromY, lengthSquared = dx * dx + dy * dy;
  for (int y = area.top; y < area.bottom; ++y) {
    for (int x = area.left; x < area.right; ++x) {
      const float px = x - fromX, py = y - fromY;
      const float along = lengthSquared > 0 ? std::clamp((px * dx + py * dy) / lengthSquared, 0.0f, 1.0f) : 0;
      const float offX = px - along * dx, offY = py - along * dy, distanceSquared = offX * offX + offY * offY;
      if (distanceSquared >= reach * reach) continue;
      const float amount = radius + 0.5f - std::sqrt(distanceSquared);
      if (amount > 0) cover(x, y, amount);
    }
  }
  return area;
}

PixelRect DrawingCanvas::stampCurve(float controlX, float controlY, float toX, float toY) {
  const float fromX = middleX, fromY = middleY;
  const float length = std::hypot(controlX - fromX, controlY - fromY) + std::hypot(toX - controlX, toY - controlY);
  const int pieces = std::clamp(static_cast<int>(length / 6), 1, 40);
  PixelRect area;
  float previousX = fromX, previousY = fromY;
  for (int piece = 1; piece <= pieces; ++piece) {
    const float t = static_cast<float>(piece) / pieces, u = 1 - t;
    const float x = u * u * fromX + 2 * u * t * controlX + t * t * toX, y = u * u * fromY + 2 * u * t * controlY + t * t * toY;
    area.include(stampSegment(previousX, previousY, x, y));
    previousX = x;
    previousY = y;
  }
  return area;
}

PixelRect DrawingCanvas::drawShape(float x, float y) {
  const PixelRect previous = shapeArea;
  restore(previous);
  if (tool == DrawingTool::Line) {
    shapeArea = stampSegment(startX, startY, x, y);
  } else {
    const float left = std::min(startX, x), right = std::max(startX, x), top = std::min(startY, y), bottom = std::max(startY, y);
    if (tool == DrawingTool::Rectangle && !brush.fillsShapes) {
      shapeArea = stampSegment(left, top, right, top);
      shapeArea.include(stampSegment(right, top, right, bottom));
      shapeArea.include(stampSegment(right, bottom, left, bottom));
      shapeArea.include(stampSegment(left, bottom, left, top));
    } else {
      const float centerX = (left + right) / 2, centerY = (top + bottom) / 2, acrossX = (right - left) / 2, acrossY = (bottom - top) / 2;
      const float half = brush.fillsShapes ? 0 : std::max(0.5f, brush.diameter / 2);
      shapeArea = {static_cast<int>(std::floor(left - half - 1)), static_cast<int>(std::floor(top - half - 1)), static_cast<int>(std::ceil(right + half + 1)) + 1,
                   static_cast<int>(std::ceil(bottom + half + 1)) + 1};
      shapeArea.clip(columns, rows);
      for (int py = shapeArea.top; py < shapeArea.bottom; ++py) {
        for (int px = shapeArea.left; px < shapeArea.right; ++px) {
          const float offX = px - centerX, offY = py - centerY;
          float distance;  // From the outline; negative inside.
          if (tool == DrawingTool::Rectangle) {
            distance = std::max(std::fabs(offX) - acrossX, std::fabs(offY) - acrossY);
          } else {
            // A first-order estimate that is exact on the outline, where it matters.
            const float radiusX = std::max(0.5f, acrossX), radiusY = std::max(0.5f, acrossY);
            const float value = std::hypot(offX / radiusX, offY / radiusY);
            const float slope = std::hypot(offX / (radiusX * radiusX), offY / (radiusY * radiusY));
            distance = slope > 1e-6f ? (value * value - value) / slope : -std::min(radiusX, radiusY);
          }
          const float amount = brush.fillsShapes ? 0.5f - distance : half + 0.5f - std::fabs(distance);
          if (amount > 0) cover(px, py, amount);
        }
      }
    }
  }
  PixelRect changed = shapeArea;
  changed.include(previous);
  return changed;
}

void DrawingCanvas::restore(const PixelRect& area) {
  for (int y = area.top; y < area.bottom; ++y) {
    const size_t start = static_cast<size_t>(y) * columns + area.left;
    std::memcpy(picture.get() + start, base.get() + start, area.width() * sizeof(uint16_t));
    std::fill_n(mask.get() + start, area.width(), uint8_t{0});
  }
}

// ---- Areas ----

PixelRect DrawingCanvas::fill(int x, int y, uint16_t color) {
  if (x < 0 || y < 0 || x >= columns || y >= rows) return {};
  const uint16_t target = pixelAt(x, y);
  if (target == color) return {};
  struct Span {
    int16_t left, right, y;
  };
  LargeVector<Span> waiting;
  PixelRect area;
  const auto isOpen = [&](int px, int py) {
    const size_t index = static_cast<size_t>(py) * columns + px;
    return mask[index] == 0 && difference(base[index], target) <= fillTolerance;
  };
  waiting.push_back({static_cast<int16_t>(x), static_cast<int16_t>(x), static_cast<int16_t>(y)});
  while (!waiting.empty()) {
    const Span span = waiting.back();
    waiting.pop_back();
    for (int start = span.left; start <= span.right; ++start) {
      if (!isOpen(start, span.y)) continue;
      int left = start, right = start;
      while (left > 0 && isOpen(left - 1, span.y)) --left;
      while (right + 1 < columns && isOpen(right + 1, span.y)) ++right;
      const size_t row = static_cast<size_t>(span.y) * columns;
      std::fill_n(mask.get() + row + left, right - left + 1, uint8_t{1});
      std::fill_n(picture.get() + row + left, right - left + 1, color);
      area.include({left, span.y, right + 1, span.y + 1});
      if (span.y > 0) waiting.push_back({static_cast<int16_t>(left), static_cast<int16_t>(right), static_cast<int16_t>(span.y - 1)});
      if (span.y + 1 < rows) waiting.push_back({static_cast<int16_t>(left), static_cast<int16_t>(right), static_cast<int16_t>(span.y + 1)});
      start = right;
    }
  }
  softenFill(area, target, color);
  for (int row = area.top; row < area.bottom; ++row) std::fill_n(mask.get() + static_cast<size_t>(row) * columns + area.left, area.width(), uint8_t{0});
  remember(area);
  return area;
}

// The soft edge of a line is a mixture of the line and what was filled. Mixing it afresh with the new colour closes the
// thin seam that would otherwise remain.
void DrawingCanvas::softenFill(PixelRect& area, uint16_t target, uint16_t color) {
  constexpr int steps[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
  const PixelRect filled = area;
  for (int y = filled.top; y < filled.bottom; ++y) {
    for (int x = filled.left; x < filled.right; ++x) {
      if (mask[static_cast<size_t>(y) * columns + x] != 1) continue;
      for (const auto& [dx, dy] : steps) {
        const int edgeX = x + dx, edgeY = y + dy, lineX = edgeX + dx, lineY = edgeY + dy;
        if (lineX < 0 || lineY < 0 || lineX >= columns || lineY >= rows) continue;
        const size_t edge = static_cast<size_t>(edgeY) * columns + edgeX;
        if (mask[edge] != 0) continue;
        const uint16_t line = base[static_cast<size_t>(lineY) * columns + lineX];
        const int whole = difference(target, line), part = difference(base[edge], line);
        if (whole <= fillTolerance || part >= whole) continue;
        picture[edge] = blend(line, color, static_cast<uint32_t>(part * 255 / whole));
        mask[edge] = 2;
        area.include({edgeX, edgeY, edgeX + 1, edgeY + 1});
      }
    }
  }
}

PixelRect DrawingCanvas::clear() {
  const PixelRect all = {0, 0, columns, rows};
  std::fill_n(picture.get(), static_cast<size_t>(columns) * rows, paper);
  remember(all);
  return all;
}

// ---- History ----

DrawingCanvas::Step DrawingCanvas::pack(const uint16_t* source, int stride, const PixelRect& area) {
  // Runs of equal pixels become a count and a value. Counts with the top bit set announce that many different pixels.
  const auto walk = [&](auto&& put) {
    const size_t total = static_cast<size_t>(area.width()) * area.height();
    const auto at = [&](size_t index) { return source[static_cast<size_t>(area.top + index / area.width()) * stride + area.left + index % area.width()]; };
    for (size_t index = 0; index < total;) {
      size_t run = 1;
      while (index + run < total && run < longestRun && at(index + run) == at(index)) ++run;
      if (run >= 3) {
        put(static_cast<uint16_t>(run));
        put(at(index));
        index += run;
        continue;
      }
      size_t mixed = run;
      while (index + mixed < total && mixed < longestRun) {
        if (index + mixed + 2 < total && at(index + mixed) == at(index + mixed + 1) && at(index + mixed) == at(index + mixed + 2)) break;
        ++mixed;
      }
      put(static_cast<uint16_t>(0x8000 | mixed));
      for (size_t offset = 0; offset < mixed; ++offset) put(at(index + offset));
      index += mixed;
    }
  };
  Step step;
  step.area = area;
  walk([&step](uint16_t) { ++step.length; });
  step.packed = allocateLarge<uint16_t>(step.length);
  if (!step.packed) return {};
  size_t written = 0;
  walk([&](uint16_t value) { step.packed[written++] = value; });
  return step;
}

void DrawingCanvas::unpack(const Step& step, uint16_t* target, int stride) {
  const int width = step.area.width();
  size_t index = 0;
  const auto put = [&](uint16_t value) {
    target[static_cast<size_t>(step.area.top + index / width) * stride + step.area.left + index % width] = value;
    ++index;
  };
  for (size_t position = 0; position < step.length;) {
    const uint16_t control = step.packed[position++];
    const size_t count = control & 0x7FFF;
    if (control & 0x8000) {
      for (size_t offset = 0; offset < count; ++offset) put(step.packed[position++]);
    } else {
      const uint16_t value = step.packed[position++];
      for (size_t offset = 0; offset < count; ++offset) put(value);
    }
  }
}

void DrawingCanvas::remember(const PixelRect& area) {
  if (area.isEmpty()) return;
  modified = true;
  while (history.size() > position) {
    historyLength -= history.back().length * sizeof(uint16_t);
    history.pop_back();
  }
  Step step = pack(base.get(), columns, area);
  step.paper = paper;
  for (int y = area.top; y < area.bottom; ++y) {
    const size_t start = static_cast<size_t>(y) * columns + area.left;
    std::memcpy(base.get() + start, picture.get() + start, area.width() * sizeof(uint16_t));
  }
  if (!step.packed) {  // Without memory for this step, earlier ones would no longer fit the picture.
    history.clear();
    position = historyLength = 0;
    return;
  }
  historyLength += step.length * sizeof(uint16_t);
  history.push_back(std::move(step));
  while (history.size() > 1 && (historyLength > historyBytes || history.size() > historySteps)) {
    historyLength -= history.front().length * sizeof(uint16_t);
    history.pop_front();
  }
  position = history.size();
}

// Swaps the stored pixels with the present ones, so the same step serves undo and redo.
PixelRect DrawingCanvas::exchange(size_t index) {
  Step& stored = history[index];
  Step present = pack(picture.get(), columns, stored.area);
  present.paper = paper;
  if (!present.packed) return {};
  unpack(stored, picture.get(), columns);
  paper = stored.paper;
  const PixelRect area = stored.area;
  for (int y = area.top; y < area.bottom; ++y) {
    const size_t start = static_cast<size_t>(y) * columns + area.left;
    std::memcpy(base.get() + start, picture.get() + start, area.width() * sizeof(uint16_t));
  }
  historyLength = historyLength - stored.length * sizeof(uint16_t) + present.length * sizeof(uint16_t);
  stored = std::move(present);
  modified = true;
  return area;
}

PixelRect DrawingCanvas::undo() {
  if (!canUndo() || drawing) return {};
  const PixelRect area = exchange(position - 1);
  if (!area.isEmpty()) --position;
  return area;
}

PixelRect DrawingCanvas::redo() {
  if (!canRedo() || drawing) return {};
  const PixelRect area = exchange(position);
  if (!area.isEmpty()) ++position;
  return area;
}

}  // namespace cyborg
