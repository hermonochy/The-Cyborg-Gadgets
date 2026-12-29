#include "Scene3D.h"

namespace cyborg {

namespace {

constexpr float nearPlane = 0.4f;
constexpr int mostCorners = 12;

}  // namespace

void Mesh::addTaper(Vec3 back, Vec2 backHalf, Vec3 front, Vec2 frontHalf, uint16_t color) {
  const auto first = static_cast<uint8_t>(points.size());
  for (const auto& [center, half] : {std::pair{back, backHalf}, std::pair{front, frontHalf}}) {
    for (const Vec2 corner : {Vec2{-1, -1}, Vec2{1, -1}, Vec2{1, 1}, Vec2{-1, 1}}) points.push_back(center + Vec3{corner.x * half.x, corner.y * half.y, 0});
  }
  const auto face = [&](int a, int b, int c, int d) { addFace({static_cast<uint8_t>(first + a), static_cast<uint8_t>(first + b), static_cast<uint8_t>(first + c), static_cast<uint8_t>(first + d)}, color); };
  face(3, 2, 1, 0);  // Back
  face(4, 5, 6, 7);  // Front
  face(3, 7, 6, 2);  // Top
  face(1, 5, 4, 0);  // Bottom
  face(2, 6, 5, 1);  // Right
  face(0, 4, 7, 3);  // Left
}

float Mesh::radius() const {
  float longest = 0;
  for (const Vec3& point : points) longest = std::max(longest, point.lengthSquared());
  return std::sqrt(longest);
}

void Scene3D::reserve(size_t faceCount, size_t pointCount) {
  faces.reserve(faceCount);
  order.reserve(faceCount);
  points.reserve(pointCount);
}

void Scene3D::begin(const Camera& view, int width, int height, const Look& chosen) {
  camera = view;
  look = chosen;
  sunlight = chosen.sun.normalized();
  columns = width;
  rows = height;
  const float halfWidth = std::max(view.center.x, static_cast<float>(width) - view.center.x) / view.focus, halfHeight = std::max(view.center.y, static_cast<float>(height) - view.center.y) / view.focus;
  sideReach = std::sqrt(1 + halfWidth * halfWidth);
  upReach = std::sqrt(1 + halfHeight * halfHeight);
  faces.clear();
  points.clear();
}

uint16_t Scene3D::faded(uint16_t color, float away) const {
  const float share = (away - look.hazeFrom) / (look.hazeTo - look.hazeFrom);
  return share <= 0 ? color : mixColors(color, look.haze, std::min(32, static_cast<int>(share * 32)));
}

bool Scene3D::canSee(Vec3 center, float radius) const {
  const Vec3 local = camera.attitude.toLocal(center - camera.position);
  if (local.z < -radius || local.z > look.hazeTo + radius) return false;
  const float halfWidth = std::max(camera.center.x, static_cast<float>(columns) - camera.center.x) / camera.focus, halfHeight = std::max(camera.center.y, static_cast<float>(rows) - camera.center.y) / camera.focus;
  return std::fabs(local.x) < local.z * halfWidth + radius * sideReach && std::fabs(local.y) < local.z * halfHeight + radius * upReach;
}

void Scene3D::polygon(const Vec3* corners, int count, uint16_t color, float depth) {
  Vec3 local[mostCorners], cut[mostCorners];
  if (count > mostCorners - 1) return;
  float middle = 0;
  int behind = 0;
  for (int index = 0; index < count; ++index) {
    local[index] = camera.attitude.toLocal(corners[index] - camera.position);
    middle += local[index].z;
    if (local[index].z < nearPlane) ++behind;
  }
  if (behind == count) return;
  middle /= static_cast<float>(count);
  if (middle > look.hazeTo) return;
  const Vec3* visible = local;
  if (behind > 0) {
    // Sutherland and Hodgman's method, for the one plane that matters: nothing may be projected from behind the camera.
    int kept = 0;
    for (int index = 0; index < count; ++index) {
      const Vec3 &from = local[index], &to = local[index + 1 == count ? 0 : index + 1];
      const bool isFromIn = from.z >= nearPlane, isToIn = to.z >= nearPlane;
      if (isFromIn) cut[kept++] = from;
      if (isFromIn != isToIn) cut[kept++] = mix(from, to, (nearPlane - from.z) / (to.z - from.z));
    }
    visible = cut;
    count = kept;
  }
  const auto first = static_cast<uint32_t>(points.size());
  float left = 1e9f, right = -1e9f, top = 1e9f, bottom = -1e9f;
  for (int index = 0; index < count; ++index) {
    const float scale = camera.focus / visible[index].z;
    const Vec2 point = {camera.center.x + visible[index].x * scale, camera.center.y - visible[index].y * scale};
    left = std::min(left, point.x), right = std::max(right, point.x), top = std::min(top, point.y), bottom = std::max(bottom, point.y);
    points.push_back(point);
  }
  if (right < 0 || bottom < 0 || left > static_cast<float>(columns) || top > static_cast<float>(rows)) {
    points.resize(first);
    return;
  }
  faces.push_back({depth >= 0 ? depth : middle, first, faded(color, middle), static_cast<uint8_t>(count), Kind::Polygon, 0});
}

void Scene3D::line(Vec3 from, Vec3 to, uint16_t color, int thickness, float depth) {
  Vec3 a = camera.attitude.toLocal(from - camera.position), b = camera.attitude.toLocal(to - camera.position);
  if (a.z < nearPlane && b.z < nearPlane) return;
  if (a.z < nearPlane) a = mix(a, b, (nearPlane - a.z) / (b.z - a.z));
  if (b.z < nearPlane) b = mix(b, a, (nearPlane - b.z) / (a.z - b.z));
  const float middle = (a.z + b.z) / 2;
  if (middle > look.hazeTo) return;
  const auto first = static_cast<uint32_t>(points.size());
  for (const Vec3& end : {a, b}) points.push_back({camera.center.x + end.x * camera.focus / end.z, camera.center.y - end.y * camera.focus / end.z});
  faces.push_back({depth >= 0 ? depth : middle, first, faded(color, middle), 2, Kind::Line, static_cast<float>(thickness)});
}

void Scene3D::disc(Vec3 center, float radius, uint16_t color, float depth) {
  const Vec3 local = camera.attitude.toLocal(center - camera.position);
  if (local.z < nearPlane || local.z > look.hazeTo) return;
  const float scale = camera.focus / local.z, size = radius * scale;
  const Vec2 point = {camera.center.x + local.x * scale, camera.center.y - local.y * scale};
  if (point.x + size < 0 || point.y + size < 0 || point.x - size > static_cast<float>(columns) || point.y - size > static_cast<float>(rows)) return;
  const auto first = static_cast<uint32_t>(points.size());
  points.push_back(point);
  faces.push_back({depth >= 0 ? depth : local.z, first, faded(color, local.z), 1, Kind::Disc, size});
}

void Scene3D::mesh(const Mesh& solid, Vec3 position, const Rotation& attitude, float scale) {
  Vec3 corners[mostCorners];
  for (const Mesh::Face& face : solid.faces) {
    const int count = std::min(static_cast<int>(face.corners.size()), mostCorners - 1);
    for (int index = 0; index < count; ++index) corners[index] = position + attitude.toWorld(solid.points[face.corners[static_cast<size_t>(index)]] * scale);
    Vec3 normal = (corners[2] - corners[0]).cross(corners[1] - corners[0]).normalized();
    if (normal.dot(camera.position - corners[0]) < 0) {
      if (!face.isTwoSided) continue;
      normal = -normal;
    }
    const float light = brightness(normal);
    polygon(corners, count, light > 1 ? mixColors(face.color, 0xFFFF, static_cast<int>((light - 1) * 60)) : shade(face.color, light));
  }
}

void Scene3D::draw(Painter& painter) {
  order.clear();
  for (size_t index = 0; index < faces.size() && index < 65535; ++index) order.push_back(static_cast<uint16_t>(index));
  std::sort(order.begin(), order.end(), [this](uint16_t a, uint16_t b) { return faces[a].depth > faces[b].depth || (faces[a].depth == faces[b].depth && a < b); });
  for (const uint16_t index : order) {
    const Face& face = faces[index];
    const Vec2* corners = &points[face.first];
    switch (face.kind) {
      case Kind::Polygon:
        painter.fillPolygon(corners, face.count, face.color);
        break;
      case Kind::Line:
        painter.line(corners[0], corners[1], face.color, static_cast<int>(face.size));
        break;
      case Kind::Disc:
        painter.fillCircle(corners[0].x, corners[0].y, std::min(face.size, 2000.0f), face.color);
        break;
    }
  }
}

void Scene3D::drawHorizon(Painter& painter, uint16_t zenith, uint16_t ground, float altitude) const {
  // Each direction's height above the horizon is a linear function of the picture's coordinates, so that bands of equal
  // colour are bounded by straight lines: two spans per band and row, whatever the camera's bank is.
  constexpr int bands = 11;
  const float edge = -std::clamp(altitude / look.hazeTo, 0.002f, 0.5f);
  const float from[bands] = {-9, edge * 2.2f, edge, 0.03f, 0.07f, 0.12f, 0.19f, 0.28f, 0.42f, 0.65f, 0.9f};  // Tangents of the height
  uint16_t colors[bands];
  colors[0] = ground;
  colors[1] = mixColors(ground, look.haze, 18);
  for (int band = 2; band < bands; ++band) colors[band] = mixColors(look.haze, zenith, (band - 2) * 32 / (bands - 3));
  const Rotation& turn = camera.attitude;
  for (int line = 0; line < rows; ++line) {
    const float up = (camera.center.y - static_cast<float>(line) - 0.5f) / camera.focus;
    const float start = turn.forward.y + turn.up.y * up - turn.right.y * camera.center.x / camera.focus, slope = turn.right.y / camera.focus;
    uint16_t* target = painter.row(line);
    int column = 0;
    float here = start;
    while (column < columns) {
      int band = bands - 1;
      while (band > 0 && here < from[band]) --band;
      // Up to where the height reaches the band's upper or lower bound
      int end = columns;
      if (std::fabs(slope) > 1e-6f) {
        const float bound = slope > 0 ? (band + 1 < bands ? from[band + 1] : 1e9f) : (band > 0 ? from[band] : -1e9f);
        const float reach = (bound - start) / slope;
        if (reach < static_cast<float>(columns)) end = std::max(column + 1, static_cast<int>(reach) + 1);
      }
      std::fill_n(target + column, end - column, colors[band]);
      column = end;
      here = start + slope * static_cast<float>(column);
    }
  }
}

}  // namespace cyborg
