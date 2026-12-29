#pragma once

#include <algorithm>
#include <cmath>

// Small mathematical building blocks for games and simulations.
namespace cyborg {

constexpr float pi = 3.14159265f;
// Not called radians() and degrees(), which Arduino defines as macros.
constexpr float toRadians(float degrees) { return degrees * pi / 180; }
constexpr float toDegrees(float radians) { return radians * 180 / pi; }

inline float mix(float from, float to, float share) { return from + (to - from) * share; }
inline float smoothStep(float share) { return share * share * (3 - 2 * share); }
// Moves towards a goal by at most step.
inline float approach(float value, float goal, float step) { return value < goal ? std::min(value + step, goal) : std::max(value - step, goal); }
// The share of the way to cover in dt so that the rest halves every halfLife seconds, whatever the frame rate.
inline float easing(float dt, float halfLife) { return 1 - std::exp2(-dt / halfLife); }
inline float wrapAngle(float angle) { return std::remainder(angle, 2 * pi); }  // To -pi..pi

struct Vec2 {
  float x = 0;
  float y = 0;

  constexpr Vec2 operator+(Vec2 other) const { return {x + other.x, y + other.y}; }
  constexpr Vec2 operator-(Vec2 other) const { return {x - other.x, y - other.y}; }
  constexpr Vec2 operator*(float factor) const { return {x * factor, y * factor}; }
  constexpr Vec2 operator/(float divisor) const { return {x / divisor, y / divisor}; }
  constexpr Vec2 operator-() const { return {-x, -y}; }
  Vec2& operator+=(Vec2 other) { return x += other.x, y += other.y, *this; }
  Vec2& operator-=(Vec2 other) { return x -= other.x, y -= other.y, *this; }
  Vec2& operator*=(float factor) { return x *= factor, y *= factor, *this; }

  constexpr float dot(Vec2 other) const { return x * other.x + y * other.y; }
  constexpr float cross(Vec2 other) const { return x * other.y - y * other.x; }
  constexpr float lengthSquared() const { return x * x + y * y; }
  float length() const { return std::sqrt(lengthSquared()); }
  float angle() const { return std::atan2(y, x); }
  Vec2 normalized() const {
    const float size = length();
    return size > 0 ? *this / size : Vec2{};
  }
  Vec2 limited(float longest) const {
    const float size = length();
    return size > longest ? *this * (longest / size) : *this;
  }
  Vec2 rotated(float angle) const {
    const float c = std::cos(angle), s = std::sin(angle);
    return {x * c - y * s, x * s + y * c};
  }
  constexpr Vec2 perpendicular() const { return {-y, x}; }
  static Vec2 fromAngle(float angle, float length = 1) { return {std::cos(angle) * length, std::sin(angle) * length}; }
};

inline float distance(Vec2 a, Vec2 b) { return (a - b).length(); }
inline Vec2 mix(Vec2 from, Vec2 to, float share) { return from + (to - from) * share; }

struct Vec3 {
  float x = 0;
  float y = 0;
  float z = 0;

  constexpr Vec3 operator+(Vec3 other) const { return {x + other.x, y + other.y, z + other.z}; }
  constexpr Vec3 operator-(Vec3 other) const { return {x - other.x, y - other.y, z - other.z}; }
  constexpr Vec3 operator*(float factor) const { return {x * factor, y * factor, z * factor}; }
  constexpr Vec3 operator/(float divisor) const { return {x / divisor, y / divisor, z / divisor}; }
  constexpr Vec3 operator-() const { return {-x, -y, -z}; }
  Vec3& operator+=(Vec3 other) { return x += other.x, y += other.y, z += other.z, *this; }
  Vec3& operator-=(Vec3 other) { return x -= other.x, y -= other.y, z -= other.z, *this; }
  Vec3& operator*=(float factor) { return x *= factor, y *= factor, z *= factor, *this; }

  constexpr float dot(Vec3 other) const { return x * other.x + y * other.y + z * other.z; }
  constexpr Vec3 cross(Vec3 other) const { return {y * other.z - z * other.y, z * other.x - x * other.z, x * other.y - y * other.x}; }
  constexpr float lengthSquared() const { return dot(*this); }
  float length() const { return std::sqrt(lengthSquared()); }
  Vec3 normalized() const {
    const float size = length();
    return size > 0 ? *this / size : Vec3{};
  }
};

inline Vec3 mix(Vec3 from, Vec3 to, float share) { return from + (to - from) * share; }

// A 3 x 3 rotation matrix. Its columns are the body's axes seen from the world.
struct Rotation {
  Vec3 right{1, 0, 0};
  Vec3 up{0, 1, 0};
  Vec3 forward{0, 0, 1};

  constexpr Vec3 toWorld(Vec3 local) const { return right * local.x + up * local.y + forward * local.z; }
  constexpr Vec3 toLocal(Vec3 world) const { return {right.dot(world), up.dot(world), forward.dot(world)}; }

  // Turns by angular rates about the body's own axes.
  void turn(Vec3 localAngle) {
    const float angle = localAngle.length();
    if (angle < 1e-9f) return;
    const Vec3 axis = toWorld(localAngle / angle);
    const float c = std::cos(angle), s = std::sin(angle);
    const auto spin = [&](Vec3 v) { return v * c + axis.cross(v) * s + axis * (axis.dot(v) * (1 - c)); };
    up = spin(up);
    forward = spin(forward);
    straighten();
  }
  // Removes the rounding errors that would otherwise skew the axes over time.
  void straighten() {
    forward = forward.normalized();
    right = up.cross(forward).normalized();
    up = forward.cross(right);
  }
  // Heading clockwise from +Z, pitch upwards, bank to the right; all in radians.
  static Rotation fromAngles(float heading, float pitch, float bank) {
    const float ch = std::cos(heading), sh = std::sin(heading), cp = std::cos(pitch), sp = std::sin(pitch), cb = std::cos(bank), sb = std::sin(bank);
    Rotation result;
    result.forward = {sh * cp, sp, ch * cp};
    const Vec3 levelRight = {ch, 0, -sh}, levelUp = result.forward.cross(levelRight);
    result.right = levelRight * cb - levelUp * sb;
    result.up = levelUp * cb + levelRight * sb;
    return result;
  }
  float heading() const { return std::atan2(forward.x, forward.z); }
  float pitch() const { return std::asin(std::clamp(forward.y, -1.0f, 1.0f)); }
  float bank() const { return std::atan2(-right.y, up.y); }
};

// ---- Collisions ----

struct Box {
  float x = 0, y = 0, width = 0, height = 0;  // Top left corner and size.
  constexpr bool contains(Vec2 point) const { return point.x >= x && point.x < x + width && point.y >= y && point.y < y + height; }
  constexpr bool overlaps(const Box& other) const {
    return x < other.x + other.width && other.x < x + width && y < other.y + other.height && other.y < y + height;
  }
  constexpr Vec2 center() const { return {x + width / 2, y + height / 2}; }
};

inline bool circlesTouch(Vec2 a, float radiusA, Vec2 b, float radiusB) { return (a - b).lengthSquared() <= (radiusA + radiusB) * (radiusA + radiusB); }
inline bool circleTouchesBox(Vec2 center, float radius, const Box& box) {
  const Vec2 nearest = {std::clamp(center.x, box.x, box.x + box.width), std::clamp(center.y, box.y, box.y + box.height)};
  return (center - nearest).lengthSquared() <= radius * radius;
}
inline Vec2 nearestOnSegment(Vec2 point, Vec2 from, Vec2 to) {
  const Vec2 along = to - from;
  const float size = along.lengthSquared();
  return size > 0 ? from + along * std::clamp((point - from).dot(along) / size, 0.0f, 1.0f) : from;
}

}  // namespace cyborg
