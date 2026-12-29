#pragma once

#include <vector>

#include "../core/Memory.h"
#include "Painter.h"

namespace cyborg {

// A solid made of flat, convex faces. Corners are listed clockwise when seen from outside.
struct Mesh {
  struct Face {
    std::vector<uint8_t> corners;  // Indices into points
    uint16_t color = 0;
    bool isTwoSided = false;
  };
  std::vector<Vec3> points;
  std::vector<Face> faces;

  void addFace(std::vector<uint8_t> corners, uint16_t color, bool isTwoSided = false) { faces.push_back({std::move(corners), color, isTwoSided}); }
  // A box whose front and back ends can differ in size and position, which is enough for fuselages, wings and houses.
  // Each end is given by its center and half its width and height.
  void addTaper(Vec3 back, Vec2 backHalf, Vec3 front, Vec2 frontHalf, uint16_t color);
  void addBox(Vec3 center, Vec3 half, uint16_t color) { addTaper(center - Vec3{0, 0, half.z}, {half.x, half.y}, center + Vec3{0, 0, half.z}, {half.x, half.y}, color); }
  float radius() const;
};

struct Camera {
  Vec3 position;
  Rotation attitude;
  float focus = 300;  // Pixels; half the picture's width divided by this is the tangent of half the angle of view.
  Vec2 center;        // Where the camera looks at, in the picture

  // The point in the picture, or false if it lies behind the camera.
  bool project(Vec3 world, Vec2& point) const {
    const Vec3 local = attitude.toLocal(world - position);
    if (local.z < 0.1f) return false;
    point = {center.x + local.x * focus / local.z, center.y - local.y * focus / local.z};
    return true;
  }
};

// Collects flat polygons in world coordinates, cuts them at the near plane, sorts them by distance and draws them from
// far to near. Distant ones fade into the haze. Nothing is allocated while the number of polygons stays the same.
class Scene3D {
 public:
  struct Look {
    uint16_t haze = 0;
    float hazeFrom = 1000, hazeTo = 5000;  // Beyond hazeTo nothing is drawn.
    Vec3 sun{0.4f, 0.8f, 0.3f};            // Towards the sun; its length does not matter.
  };

  Scene3D() { reserve(1400, 5600); }
  void reserve(size_t faceCount, size_t pointCount);
  void begin(const Camera& view, int width, int height, const Look& chosen);
  const Camera& view() const { return camera; }

  // depth decides the drawing order; without it, the middle of the polygon counts.
  void polygon(const Vec3* corners, int count, uint16_t color, float depth = -1);
  void triangle(Vec3 a, Vec3 b, Vec3 c, uint16_t color, float depth = -1) {
    const Vec3 corners[] = {a, b, c};
    polygon(corners, 3, color, depth);
  }
  void line(Vec3 from, Vec3 to, uint16_t color, int thickness = 1, float depth = -1);
  void disc(Vec3 center, float radius, uint16_t color, float depth = -1);  // Always round, for clouds, smoke and lights.
  void mesh(const Mesh& solid, Vec3 position, const Rotation& attitude, float scale = 1);
  bool canSee(Vec3 center, float radius) const;  // Whether a ball may be in the picture; quick, to leave things out early.
  float brightness(Vec3 normal) const { return std::clamp(0.78f + 0.3f * normal.dot(sunlight), 0.5f, 1.08f); }

  void draw(Painter& painter);
  size_t size() const { return faces.size(); }

  // Sky and ground, divided by the horizon. Drawn before everything else. altitude is the height above the ground,
  // which decides how far below the horizon the land disappears in the haze.
  void drawHorizon(Painter& painter, uint16_t zenith, uint16_t ground, float altitude) const;

 private:
  enum class Kind : uint8_t { Polygon, Line, Disc };
  struct Face {
    float depth;
    uint32_t first;
    uint16_t color;
    uint8_t count;
    Kind kind;
    float size;
  };
  uint16_t faded(uint16_t color, float away) const;

  Camera camera;
  Look look;
  Vec3 sunlight;
  int columns = 0, rows = 0;
  float sideReach = 1, upReach = 1;  // How much wider than its angle of view the picture is at distance 1
  LargeVector<Face> faces;
  LargeVector<Vec2> points;
  LargeVector<uint16_t> order;
};

}  // namespace cyborg
