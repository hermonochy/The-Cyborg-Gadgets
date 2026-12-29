#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <random>
#include <vector>

#include "../../src/graphics/DrawingCanvas.h"
#include "../../src/media/ImageDecoder.h"
#include "../../src/media/PngWriter.h"
#include "Bench.h"
#include "Check.h"

using namespace cyborg;

namespace {

std::vector<uint16_t> copyOf(const DrawingCanvas& canvas) { return {canvas.pixels(), canvas.pixels() + canvas.width() * canvas.height()}; }

void stroke(DrawingCanvas& canvas, DrawingTool tool, const Brush& brush, std::initializer_list<std::pair<float, float>> points) {
  bool isFirst = true;
  for (const auto& [x, y] : points) {
    isFirst ? canvas.begin(tool, brush, x, y) : canvas.extend(x, y);
    isFirst = false;
  }
  canvas.finish();
}

}  // namespace

TEST(strokesHaveNoGaps) {
  DrawingCanvas canvas;
  CHECK(canvas.create(200, 200, 0x0000));
  // Far apart, as touch points are when the finger moves fast.
  stroke(canvas, DrawingTool::Brush, {0xFFFF, 6}, {{10, 100}, {90, 100}, {190, 100}});
  for (int x = 10; x <= 190; ++x) EQUAL(canvas.pixelAt(x, 100), 0xFFFF);
  EQUAL(canvas.pixelAt(100, 90), 0x0000);
  // A stroke that crosses itself with a soft edge gets no darker there.
  DrawingCanvas soft;
  soft.create(60, 60, 0x0000);
  stroke(soft, DrawingTool::Brush, {0xFFFF, 3}, {{10, 30}, {50, 30}});
  const auto once = copyOf(soft);
  soft.undo();
  stroke(soft, DrawingTool::Brush, {0xFFFF, 3}, {{10, 30}, {50, 30}, {10, 30}, {50, 30}});
  CHECK(std::equal(once.begin(), once.end(), soft.pixels()));
}

TEST(shapesAndFilling) {
  DrawingCanvas canvas;
  canvas.create(120, 120, 0x0000);
  // Dragged through a larger size first, which must leave nothing behind.
  stroke(canvas, DrawingTool::Rectangle, {0xF800, 4}, {{20, 20}, {110, 110}, {100, 80}});
  EQUAL(canvas.pixelAt(60, 20), 0xF800);
  EQUAL(canvas.pixelAt(100, 50), 0xF800);
  EQUAL(canvas.pixelAt(60, 50), 0x0000);
  EQUAL(canvas.pixelAt(110, 110), 0x0000);
  const PixelRect filled = canvas.fill(60, 50, 0x07E0);
  EQUAL(canvas.pixelAt(60, 50), 0x07E0);
  EQUAL(canvas.pixelAt(5, 5), 0x0000);
  CHECK(filled.left >= 20 && filled.right <= 101);
  stroke(canvas, DrawingTool::Ellipse, {0x001F, 2, true}, {{30, 30}, {90, 70}});
  EQUAL(canvas.pixelAt(60, 50), 0x001F);
  EQUAL(canvas.pixelAt(32, 32), 0x07E0);  // Outside the ellipse, inside its box.
  stroke(canvas, DrawingTool::Eraser, {0xFFFF, 20}, {{60, 50}, {61, 50}});
  EQUAL(canvas.pixelAt(60, 50), 0x0000);
}

TEST(undoAndRedoRestoreEveryPixel) {
  DrawingCanvas canvas;
  canvas.create(160, 140, 0x1234);
  std::mt19937 random(7);
  const auto anywhere = [&](int limit) { return static_cast<float>(static_cast<int>(random() % static_cast<unsigned>(limit + 40)) - 20); };
  std::vector<std::vector<uint16_t>> states = {copyOf(canvas)};
  for (int step = 0; step < 40; ++step) {
    const Brush brush = {static_cast<uint16_t>(random()), 1.0f + static_cast<float>(random() % 30), random() % 2 == 0};
    const int kind = static_cast<int>(random() % 8);
    if (kind == 6) {
      canvas.fill(static_cast<int>(anywhere(160)), static_cast<int>(anywhere(140)), brush.color);
    } else if (kind == 7) {
      canvas.setBackground(brush.color);
    } else {
      stroke(canvas, static_cast<DrawingTool>(kind % 5), brush, {{anywhere(160), anywhere(140)}, {anywhere(160), anywhere(140)}, {anywhere(160), anywhere(140)}});
    }
    const auto now = copyOf(canvas);
    if (now != states.back() || kind == 7) states.push_back(now);
  }
  size_t back = 0;
  while (canvas.canUndo()) {
    canvas.undo();
    ++back;
  }
  CHECK(back >= states.size() - 1);
  CHECK(copyOf(canvas) == states.front());
  while (canvas.canRedo()) canvas.redo();
  CHECK(copyOf(canvas) == states.back());
}

TEST(historyStaysWithinItsLimit) {
  DrawingCanvas canvas;
  canvas.create(800, 800, 0x0000);
  std::mt19937 random(3);
  HeapArray<uint16_t> noise = allocateLarge<uint16_t>(640000);
  for (int index = 0; index < 640000; ++index) noise[index] = static_cast<uint16_t>(random());
  CHECK(canvas.adopt(std::move(noise), 800, 800));
  for (int step = 0; step < 100; ++step) {
    const auto at = static_cast<float>(step * 7);
    stroke(canvas, DrawingTool::Brush, {0xFFFF, 60}, {{at, 0}, {at, 799}});
    CHECK(canvas.historySize() <= DrawingCanvas::historyBytes);
  }
  CHECK(canvas.canUndo());
  canvas.clear();  // More than the limit in one step still can be undone.
  canvas.undo();
  CHECK(canvas.pixelAt(799, 400) != 0x0000 || canvas.pixelAt(798, 400) != 0x0000);
}

TEST(pngFilesComeBackUnchanged) {
  Bench& bench = newBench();
  std::mt19937 random(5);
  for (const auto& [width, height, kind] : {std::tuple{410, 502, 0}, std::tuple{502, 410, 1}, std::tuple{37, 61, 2}, std::tuple{1, 1, 2}, std::tuple{900, 300, 2}}) {
    std::vector<uint16_t> pixels(static_cast<size_t>(width) * height);
    for (int y = 0; y < height; ++y) {
      for (int x = 0; x < width; ++x) {
        const bool isLine = std::abs(x - y) < 4 || (x / 40 + y / 60) % 3 == 0;
        pixels[static_cast<size_t>(y * width + x)] = kind == 0 ? (isLine ? 0xF81F : 0x0000) : kind == 1 ? static_cast<uint16_t>((x >> 4) << 11 | (y >> 3 & 63) << 5) : static_cast<uint16_t>(random());
      }
    }
    CHECK(bench.files.replaceContent("/sdcard/drawing.png", [&](OpenFile& file) { return writePng(file, pixels.data(), width, height); }) == FileError::None);
    DecodedImage image;
    const std::atomic<bool> cancelled{false};
    CHECK(decodeImage(bench.files, "/sdcard/drawing.png", image, cancelled) == ImageError::None);
    EQUAL(image.width, width);
    EQUAL(image.height, height);
    CHECK(std::equal(pixels.begin(), pixels.end(), image.pixels.get()));
    // Another program has to agree.
    CHECK(std::system("ffmpeg -v error -xerror -i /sdcard/drawing.png -f null - 2>/dev/null") == 0);
    FileInfo info;
    bench.files.info("/sdcard/drawing.png", info);
    if (kind != 2) CHECK(info.size < 40000);
  }
}
