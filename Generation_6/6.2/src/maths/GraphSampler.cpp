#include "GraphSampler.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "../core/Rtos.h"

namespace cyborg {

namespace {

constexpr int samplesPerPixel = 2;
constexpr int narrowingSteps = 24;
constexpr double suspiciousJumpPixels = 12;
constexpr float farAway = 20000;  // Keeps pixel coordinates well inside the range of float arithmetic.

class Sampler {
 public:
  Sampler(const Expression& expression, AngleMode angleMode, const GraphView& graphView, int viewWidth, int viewHeight)
      : function(expression), angles(angleMode), view(graphView), width(viewWidth), height(viewHeight) {}

  // The curve's height in pixels, or NaN where it is undefined.
  double at(double pixelX) const {
    Variables variables;
    variables.x = view.fromPixelX(pixelX, width);
    const Evaluation result = function.evaluate(variables, angles);
    return result ? view.toPixelY(result.value, height) : NAN;
  }

  // Closes in on the steepest part of a step. Afterwards low and high are neighbours on either side of it.
  bool isBroken(double& low, double& lowValue, double& high, double& highValue) const {
    const double before = std::fabs(highValue - lowValue);
    for (int step = 0; step < narrowingSteps; ++step) {
      const double middle = (low + high) / 2;
      if (middle <= low || middle >= high) break;
      const double value = at(middle);
      if (std::isnan(value)) return true;
      if (std::fabs(value - lowValue) > std::fabs(highValue - value)) {
        high = middle;
        highValue = value;
      } else {
        low = middle;
        lowValue = value;
      }
      if (std::fabs(highValue - lowValue) < 1) return false;
    }
    // A continuous curve's step shrinks with the interval; a break stays or grows.
    return std::fabs(highValue - lowValue) > before / 100;
  }

  // Finds where a curve begins or ends between a defined and an undefined point.
  void findEdge(double& defined, double& value, double undefined) const {
    for (int step = 0; step < narrowingSteps; ++step) {
      const double middle = (defined + undefined) / 2;
      const double candidate = at(middle);
      if (std::isnan(candidate)) {
        undefined = middle;
      } else {
        defined = middle;
        value = candidate;
      }
    }
  }

 private:
  const Expression& function;
  AngleMode angles;
  const GraphView& view;
  int width;
  int height;
};

float limited(double pixel) { return static_cast<float>(std::clamp<double>(pixel, -farAway, farAway)); }

}  // namespace

LargeVector<GraphPoint> sampleGraph(const Expression& function, AngleMode angles, const GraphView& view, int width, int height,
                                    const std::atomic<bool>& cancelled) {
  LargeVector<GraphPoint> points;
  if (!function.isValid()) return points;
  const Sampler sampler(function, angles, view, width, height);
  const int count = width * samplesPerPixel + 1;
  points.reserve(static_cast<size_t>(count) + 32);
  const auto add = [&points](double x, double y, bool starts) { points.push_back({static_cast<float>(x), limited(y), starts}); };

  double previousX = 0, previousY = NAN;
  for (int index = 0; index < count && !cancelled; ++index) {
    breathe();
    const double x = static_cast<double>(index) / samplesPerPixel, y = sampler.at(x);
    if (index > 0 && std::isnan(previousY) != std::isnan(y)) {
      double edgeX = std::isnan(y) ? previousX : x, edgeY = std::isnan(y) ? previousY : y;
      sampler.findEdge(edgeX, edgeY, std::isnan(y) ? x : previousX);
      add(edgeX, edgeY, !std::isnan(y));
      if (!std::isnan(y)) add(x, y, false);
    } else if (!std::isnan(y)) {
      bool starts = index == 0;
      const bool bothOutside = (y < 0 && previousY < 0) || (y > height && previousY > height);
      if (!starts && std::fabs(y - previousY) > suspiciousJumpPixels && !bothOutside) {
        double low = previousX, lowY = previousY, high = x, highY = y;
        if (sampler.isBroken(low, lowY, high, highY)) {
          add(low, lowY, false);
          add(high, highY, true);
        }
      }
      add(x, y, starts);
    }
    previousX = x;
    previousY = y;
  }
  return points;
}

void drawGraph(const LargeVector<GraphPoint>& points, uint16_t* pixels, uint8_t* coverage, int width, int height, uint32_t color, float thickness) {
  std::memset(coverage, 0, static_cast<size_t>(width) * height);
  const float radius = thickness / 2, reach = radius + 1;
  for (size_t index = 1; index < points.size(); ++index) {
    const GraphPoint& to = points[index];
    if (to.startsLine) continue;
    const GraphPoint& from = points[index - 1];
    const float dx = to.x - from.x, dy = to.y - from.y, lengthSquared = dx * dx + dy * dy;
    breathe();
    const int top = std::max(0, static_cast<int>(std::floor(std::min(from.y, to.y) - reach)));
    const int bottom = std::min(height - 1, static_cast<int>(std::ceil(std::max(from.y, to.y) + reach)));
    const int left = std::max(0, static_cast<int>(std::floor(std::min(from.x, to.x) - reach)));
    const int right = std::min(width - 1, static_cast<int>(std::ceil(std::max(from.x, to.x) + reach)));
    for (int y = top; y <= bottom; ++y) {
      uint8_t* line = coverage + static_cast<size_t>(y) * width;
      for (int x = left; x <= right; ++x) {
        const float px = x - from.x, py = y - from.y;
        const float along = lengthSquared > 0 ? std::clamp((px * dx + py * dy) / lengthSquared, 0.0f, 1.0f) : 0;
        const float awayX = px - along * dx, awayY = py - along * dy;
        const float inside = radius + 0.5f - std::sqrt(awayX * awayX + awayY * awayY);
        if (inside <= 0) continue;
        line[x] = std::max(line[x], static_cast<uint8_t>(std::min(1.0f, inside) * 255));
      }
    }
  }
  const int red = color >> 19 & 31, green = color >> 10 & 63, blue = color >> 3 & 31;
  for (size_t index = 0; index < static_cast<size_t>(width) * height; ++index) {
    const int alpha = coverage[index];
    if (alpha == 0) continue;
    const uint16_t under = pixels[index];
    const auto mix = [alpha](int over, int below) { return (over * alpha + below * (255 - alpha) + 127) / 255; };
    pixels[index] = static_cast<uint16_t>(mix(red, under >> 11) << 11 | mix(green, under >> 5 & 63) << 5 | mix(blue, under & 31));
  }
}

double gridStep(double unitsPerPixel, double wantedPixels) {
  const double wanted = unitsPerPixel * wantedPixels;
  const double decade = std::pow(10, std::floor(std::log10(wanted)));
  for (const double factor : {1.0, 2.0, 5.0}) {
    if (decade * factor >= wanted * 0.999) return decade * factor;
  }
  return decade * 10;
}

}  // namespace cyborg
