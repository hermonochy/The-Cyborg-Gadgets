#pragma once

#include <cstdint>

#include "../../../graphics/Vectors.h"

namespace cyborg {

// The sea from above: x points east and y north, in metres. Headings count clockwise from north, in radians.
inline Vec2 fromHeading(float heading, float length = 1) { return {std::sin(heading) * length, std::cos(heading) * length}; }
inline float headingOf(Vec2 way) { return std::atan2(way.x, way.y); }

// Wind that changes in strength and direction from place to place and with time.
struct WindField {
  float speed = 6;    // m/s
  float from = 0;     // The direction it comes from
  float gusts = 0.3f; // How much it varies
  uint32_t seed = 1;

  Vec2 at(Vec2 place, float seconds) const;             // The velocity of the air
  float strength(Vec2 place, float seconds) const;      // Relative to speed; about 1 on average
};

// A small keelboat with one sail. The wind meets the sail at an angle that depends on the course, the boat's own speed
// and the sheet; from lift and drag follow drive, leeway and heel. Nothing here knows rules such as "no sailing into
// the wind": they come out of the forces.
class SailBoat {
 public:
  static constexpr float length = 6.2f, mass = 420, sailArea = 17;

  struct Controls {
    float rudder = 0;  // -1 left to 1 right
    float sheet = 0.3f;// 0 pulled in to 1 let out
    float hike = 1;    // 0 to 1: how far the crew leans out against the heel
  };

  void place(Vec2 where, float course);
  void step(const Controls& controls, Vec2 wind, float dt);

  float knots() const { return velocity.length() * 1.944f; }
  float forwardSpeed() const { return velocity.dot(fromHeading(heading)); }
  Vec2 apparentWind() const { return apparent; }       // The velocity of the air as felt on board
  float apparentAngle() const { return windAngle; }    // Where it comes from, from the bow; positive from the right
  float boomAngle() const { return boom; }             // Positive to the right
  float sailAttack() const { return attack; }
  bool isLuffing() const { return attack < 0.12f; }
  bool isCapsized() const { return capsizedFor > 0; }
  float bestSheet() const;                             // For the present wind; what a good sailor would choose
  static float sheetAngle(float sheet) { return 0.09f + 1.42f * sheet; }

  Vec2 position, velocity;
  float heading = 0, turning = 0;
  float heel = 0, heeling = 0;  // Positive to the right
  float sailShare = 1;          // Below 1 for a reefed sail
  float capsizedFor = 0;
  int capsizes = 0;
  bool hasGybed = false;        // The boom has just swung across with force.

 private:
  Vec2 apparent;
  float windAngle = 0, boom = 0, attack = 0;
};

}  // namespace cyborg
