#include <algorithm>
#include <cmath>

#include "../../src/maths/GraphSampler.h"
#include "Check.h"

using namespace cyborg;

namespace {

constexpr int width = 410;
constexpr int height = 502;

LargeVector<GraphPoint> sample(const std::string& text, double unitsPerPixel = 0.05) {
  GraphView view;
  view.unitsPerPixelX = view.unitsPerPixelY = unitsPerPixel;
  std::atomic<bool> cancelled{false};
  return sampleGraph(Expression::parse(text), AngleMode::Radians, view, width, height, cancelled);
}

int pieces(const LargeVector<GraphPoint>& points) {
  return static_cast<int>(std::count_if(points.begin(), points.end(), [](const GraphPoint& point) { return point.startsLine; }));
}

}  // namespace

TEST(continuousCurvesStayWhole) {
  for (const char* text : {"x", "x^2", "x^9", "exp(x)", "sin(x)", "100sin(20x)", "abs(x)", "x^(1/3)", "1000x", "tanh(500x)"}) {
    if (pieces(sample(text)) != 1) printf("  %s\n", text);
    EQUAL(pieces(sample(text)), 1);
  }
}

TEST(brokenCurvesAreSplit) {
  EQUAL(pieces(sample("1/x")), 2);
  EQUAL(pieces(sample("1/(x-0.013)")), 2);
  EQUAL(pieces(sample("floor(x)", 0.01)), 6);  // From -2.05 to 2.05.
  EQUAL(pieces(sample("tan(x)")), 7);  // Six asymptotes between -10.25 and 10.25.
  EQUAL(pieces(sample("sign(x)")), 3);
  EQUAL(pieces(sample("sqrt(x)")), 1);
  EQUAL(pieces(sample("ln(x)")), 1);
  EQUAL(pieces(sample("sqrt(x^2-4)")), 2);
}

TEST(curvesReachTheirEdges) {
  const auto root = sample("sqrt(x)");
  NEAR(root.front().x, width / 2.0, 0.01);
  NEAR(root.front().y, height / 2.0, 0.1);
  const auto hyperbola = sample("1/x");
  float lowest = 0, highest = 0;
  for (const GraphPoint& point : hyperbola) {
    lowest = std::max(lowest, point.y);
    highest = std::min(highest, point.y);
  }
  CHECK(lowest > height && highest < 0);  // Both branches leave the screen.
}

TEST(drawnCurveCoversItsPixels) {
  const auto line = sample("0");
  std::vector<uint16_t> pixels(width * height);
  std::vector<uint8_t> coverage(width * height);
  drawGraph(line, pixels.data(), coverage.data(), width, height, 0xFFFFFF, 3);
  EQUAL(pixels[height / 2 * width + 200], 0xFFFF);
  EQUAL(pixels[(height / 2 + 1) * width + 200], 0xFFFF);
  EQUAL(pixels[(height / 2 + 4) * width + 200], 0);
}

TEST(gridSteps) {
  NEAR(gridStep(0.05, 74), 5, 1e-9);
  NEAR(gridStep(0.01, 74), 1, 1e-9);
  NEAR(gridStep(0.0001, 74), 0.01, 1e-12);
  NEAR(gridStep(1000, 74), 100000, 1e-6);
}
