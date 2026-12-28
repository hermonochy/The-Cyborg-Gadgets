#pragma once

#include <atomic>
#include <cstdint>

#include "../core/Memory.h"
#include "Expression.h"

namespace cyborg {

// The part of the plane that is on screen.
struct GraphView {
  double centreX = 0;
  double centreY = 0;
  double unitsPerPixelX = 0.05;
  double unitsPerPixelY = 0.05;

  double toPixelX(double x, int width) const { return (x - centreX) / unitsPerPixelX + width / 2.0; }
  double toPixelY(double y, int height) const { return height / 2.0 - (y - centreY) / unitsPerPixelY; }
  double fromPixelX(double pixel, int width) const { return centreX + (pixel - width / 2.0) * unitsPerPixelX; }
  double fromPixelY(double pixel, int height) const { return centreY + (height / 2.0 - pixel) * unitsPerPixelY; }
};

struct GraphPoint {
  float x;  // In pixels; may lie far outside the view.
  float y;
  bool startsLine;  // Not joined to the point before.
};

// Follows a function across the view. Gaps in its domain, jumps and asymptotes split the curve: wherever two
// neighbouring samples differ strongly, the step is narrowed down to see whether it is steep or broken.
LargeVector<GraphPoint> sampleGraph(const Expression& function, AngleMode angles, const GraphView& view, int width, int height,
                                    const std::atomic<bool>& cancelled);

// Draws a curve with smooth edges into RGB565 pixels. coverage is scratch space of width * height bytes.
void drawGraph(const LargeVector<GraphPoint>& points, uint16_t* pixels, uint8_t* coverage, int width, int height, uint32_t color, float thickness);

// The distance between grid lines, from the series 1, 2, 5, 10..., that comes closest to the wanted number of pixels.
double gridStep(double unitsPerPixel, double wantedPixels);

}  // namespace cyborg
