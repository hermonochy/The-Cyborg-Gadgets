#pragma once

#include <cmath>
#include <functional>
#include <memory>

#include "PdfValue.h"

struct FT_Outline_;

namespace cyborg::pdf {

struct Point {
  float x = 0, y = 0;
};

// Maps (x, y) to (a x + c y + e, b x + d y + f), as everywhere in PDF.
struct Matrix {
  float a = 1, b = 0, c = 0, d = 1, e = 0, f = 0;
  Point apply(float x, float y) const { return {a * x + c * y + e, b * x + d * y + f}; }
  Matrix after(const Matrix& first) const {  // First that one, then this.
    return {a * first.a + c * first.b, b * first.a + d * first.b, a * first.c + c * first.d, b * first.c + d * first.d, a * first.e + c * first.f + e, b * first.e + d * first.f + f};
  }
  float determinant() const { return a * d - b * c; }
  float scale() const { return std::sqrt(std::abs(determinant())); }
  bool invert(Matrix& result) const;
};

// Lines and curves in pixels of the page. Everything has been through the matrix that was in force when it was added.
class Path {
 public:
  enum class Step : uint8_t { Move, Line, Curve, Close };
  void moveTo(Point point);
  void lineTo(Point point);
  void curveTo(Point first, Point second, Point end);
  void close();
  void clear() { steps.clear(), points.clear(); }
  bool isEmpty() const { return points.empty(); }
  size_t size() const { return points.size(); }
  void bounds(Point& least, Point& most) const;
  // Whether it is a rectangle with upright sides, which most clipping paths are.
  bool isRectangle(Point& least, Point& most) const;
  void append(const Path& other, const Matrix& matrix);

  LargeVector<Step> steps;
  LargeVector<Point> points;
};

struct Stroke {
  float width = 1;  // In pixels.
  int cap = 0, join = 0;
  float miterLimit = 10;
  LargeVector<float> dashes;  // In pixels.
  float dashStart = 0;
};

// Eight bits of coverage for every pixel of the target.
struct Mask {
  HeapArray<uint8_t> values;
};

// What may be painted on: a rectangle, and a mask when that is not enough.
struct Clip {
  int left = 0, top = 0, right = 0, bottom = 0;
  std::shared_ptr<const Mask> mask;
  bool isEmpty() const { return left >= right || top >= bottom; }
};

enum class Blend : uint8_t { Normal, Multiply, Screen, Darken, Lighten, Overlay };

// Colour, or something that gives a colour for each pixel. shade may leave a pixel out by returning false.
struct Paint {
  uint32_t color = 0;     // 0xRRGGBB
  uint8_t alpha = 255;
  Blend blend = Blend::Normal;
  const std::function<bool(int x, int y, uint32_t& color)>* shade = nullptr;
};

// A piece of a page as pixels: width by height of them, starting at (left, top) of the whole page.
struct Target {
  uint16_t* pixels = nullptr;  // RGB565
  int left = 0, top = 0, width = 0, height = 0;
};

class Painter {
 public:
  explicit Painter(const Target& where) : target(where) {}

  const Target& area() const { return target; }
  Clip whole() const { return {target.left, target.top, target.left + target.width, target.top + target.height, nullptr}; }
  void fill(const Path& path, bool isEvenOdd, const Paint& paint, const Clip& clip);
  void stroke(const Path& path, const Stroke& stroke, const Paint& paint, const Clip& clip);
  void intersect(Clip& clip, const Path& path, bool isEvenOdd);
  void intersect(Clip& clip, const std::function<uint8_t(int x, int y)>& coverage);
  void intersect(Clip& clip, const Path& path, const Stroke& stroke);
  // A glyph that has been drawn before, with its corner at (x, y).
  void stamp(const uint8_t* coverage, int x, int y, int width, int height, int stride, const Paint& paint, const Clip& clip);
  void span(int x, int y, int length, uint8_t coverage, const Paint& paint, const Clip& clip);
  void pixel(int x, int y, uint32_t color, uint8_t alpha, Blend blend, const Clip& clip);
  // The coverage of a path alone, for width by height pixels from (left, top) on.
  static void cover(const Path& path, int left, int top, int width, int height, uint8_t* coverage);

 private:
  using Spans = std::function<void(int x, int y, int length, uint8_t coverage)>;
  void raster(const Path& path, bool isEvenOdd, const Clip& clip, const Spans& spans);
  void rasterOutline(FT_Outline_& outline, const Clip& clip, const Spans& spans);
  void strokeSpans(const Path& path, const Stroke& stroke, const Clip& clip, const Spans& spans);

  Target target;
};

uint16_t toFiveSixFive(uint32_t color);

}  // namespace cyborg::pdf
