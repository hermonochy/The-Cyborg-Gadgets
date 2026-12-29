#include <cmath>
#include <numeric>
#include <vector>

#include "../../src/hardware/PixelRotation.h"
#include "../../src/services/OrientationFilter.h"
#include "Check.h"

using namespace cyborg;

namespace {

constexpr int panelWidth = 410, panelHeight = 502;
constexpr ScreenOrientation all[] = {ScreenOrientation::Portrait, ScreenOrientation::LeftEdgeUp, ScreenOrientation::UpsideDown, ScreenOrientation::RightEdgeUp};

// Feeds the same reading for a while and returns the answer.
ScreenOrientation settle(OrientationFilter& filter, const Vector3& g, uint32_t& now, int milliseconds = 1500) {
  for (int elapsed = 0; elapsed < milliseconds; elapsed += 100) filter.sample(g, now += 100);
  return filter.current();
}

}  // namespace

TEST(turnedPixelsLandWhereTheirAreaSays) {
  for (const ScreenOrientation orientation : all) {
    const PixelArea area = {24, 60, 14, 6};
    const int stride = 20;
    std::vector<uint16_t> source(static_cast<size_t>(stride) * area.height);
    std::iota(source.begin(), source.end(), uint16_t{0x100});
    std::vector<uint16_t> target(static_cast<size_t>(area.width) * area.height);
    turnPixels(source.data(), area.width, area.height, stride, orientation, target.data());
    const PixelArea onPanel = toPanel(area, orientation, panelWidth, panelHeight);
    EQUAL(onPanel.width * onPanel.height, area.width * area.height);
    for (int y = 0; y < area.height; ++y) {
      for (int x = 0; x < area.width; ++x) {
        const PixelArea pixel = toPanel({area.x + x, area.y + y, 1, 1}, orientation, panelWidth, panelHeight);
        CHECK(pixel.x >= onPanel.x && pixel.x < onPanel.x + onPanel.width && pixel.y >= onPanel.y && pixel.y < onPanel.y + onPanel.height);
        const uint16_t found = target[static_cast<size_t>((pixel.y - onPanel.y) * onPanel.width + pixel.x - onPanel.x)];
        EQUAL(static_cast<uint16_t>(found << 8 | found >> 8), source[static_cast<size_t>(y * stride + x)]);
      }
    }
  }
}

TEST(gameFramesLandLikeEverythingElse) {
  for (const int scale : {1, 2}) {
    for (const ScreenOrientation orientation : all) {
      const bool isWide = isLandscape(orientation);
      const int width = (isWide ? panelHeight : panelWidth) / scale, height = (isWide ? panelWidth : panelHeight) / scale;
      std::vector<uint16_t> picture(static_cast<size_t>(width) * height);
      std::iota(picture.begin(), picture.end(), uint16_t{0});
      std::vector<uint16_t> panel(static_cast<size_t>(panelWidth) * panelHeight);
      const ScreenFrame frame = {picture.data(), width, height, scale, orientation};
      for (int row = 0; row < panelHeight; row += 8) turnFrameRows(frame, row, std::min(8, panelHeight - row), panelWidth, panelHeight, &panel[static_cast<size_t>(row) * panelWidth]);
      int wrong = 0;
      for (int y = 0; y < height * scale; y += 3) {
        for (int x = 0; x < width * scale; x += 3) {
          const PixelArea spot = toPanel({x, y, 1, 1}, orientation, panelWidth, panelHeight);
          const uint16_t found = panel[static_cast<size_t>(spot.y) * panelWidth + spot.x];
          wrong += static_cast<uint16_t>(found << 8 | found >> 8) != picture[static_cast<size_t>(y / scale) * width + x / scale];
        }
      }
      EQUAL(wrong, 0);
    }
  }
}

TEST(turningInPlace) {
  for (const int count : {12, 15}) {
    std::vector<uint16_t> pixels(static_cast<size_t>(count));
    std::iota(pixels.begin(), pixels.end(), uint16_t{1});
    turnPixels(pixels.data(), count / 3, 3, count / 3, ScreenOrientation::UpsideDown, pixels.data());
    for (int index = 0; index < count; ++index) EQUAL(pixels[static_cast<size_t>(index)], static_cast<uint16_t>((count - index) << 8));
  }
}

TEST(orientationFollowsGravity) {
  OrientationFilter filter;
  uint32_t now = 0;
  EQUAL(static_cast<int>(settle(filter, {1, 0, 0}, now)), static_cast<int>(ScreenOrientation::Portrait));
  EQUAL(static_cast<int>(settle(filter, {0, -1, 0}, now)), static_cast<int>(ScreenOrientation::LeftEdgeUp));
  EQUAL(static_cast<int>(settle(filter, {-0.7f, 0, -0.7f}, now)), static_cast<int>(ScreenOrientation::UpsideDown));
  EQUAL(static_cast<int>(settle(filter, {0, 0.6f, -0.8f}, now)), static_cast<int>(ScreenOrientation::RightEdgeUp));
  // Lying flat, face up or down, keeps the last answer.
  EQUAL(static_cast<int>(settle(filter, {0.1f, -0.1f, -1}, now)), static_cast<int>(ScreenOrientation::RightEdgeUp));
  EQUAL(static_cast<int>(settle(filter, {0.05f, -0.2f, 0.98f}, now)), static_cast<int>(ScreenOrientation::RightEdgeUp));
}

TEST(orientationDoesNotFlutter) {
  OrientationFilter filter;
  uint32_t now = 0;
  settle(filter, {1, 0, 0}, now);
  // Rocking around the diagonal.
  int changes = 0;
  for (int step = 0; step < 200; ++step) {
    const float angle = (45 + 9 * std::sin(step * 0.7f)) * 3.14159f / 180;
    changes += filter.sample({std::cos(angle), std::sin(angle), 0}, now += 100);
  }
  EQUAL(changes, 0);
  // A short swing and hard shaking.
  settle(filter, {0, 1, 0}, now, 200);
  EQUAL(static_cast<int>(settle(filter, {1, 0, 0}, now)), static_cast<int>(ScreenOrientation::Portrait));
  for (int step = 0; step < 50; ++step) changes += filter.sample({0, step % 2 ? 2.5f : -2.5f, 0}, now += 20);
  EQUAL(changes, 0);
}
