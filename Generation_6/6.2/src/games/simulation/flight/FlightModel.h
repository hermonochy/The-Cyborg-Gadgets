#pragma once

#include <cstdint>
#include <functional>
#include <vector>

#include "../../../graphics/Vectors.h"

namespace cyborg {

// All values are in metres, kilograms, seconds, newtons and radians. In the world, x points east, y up and z north; in
// an aircraft, x points to the right wing, y up and z forward.
struct AircraftType {
  const char* name;
  const char* summary;
  float mass, wingArea, span, length;
  float liftAtZero, liftSlope, stallAngle;  // The lift coefficient against the angle of attack
  float drag, inducedDrag;                  // The coefficients of drag = drag + inducedDrag * lift^2
  float staticThrust, power;                // A propeller gives power / speed but at most staticThrust. Power 0 is a jet.
  float fuel, burn;                         // Kilograms, and kilograms per second at full throttle
  float rollRate, pitchAuthority;           // Radians per second at cruising speed; relative strength of the elevator
  float cruise, neverExceed, loadLimit;     // m/s, m/s, g
  float flapLift, flapDrag, gearDrag;       // Added when fully extended
  bool hasRetractableGear;
  bool hasFlaps() const { return flapLift > 0; }
  bool hasEngine() const { return staticThrust > 0; }
  float stallSpeed(float flaps, float airDensity = 1.225f) const;  // In level flight
};

const std::vector<AircraftType>& aircraftTypes();

struct FlightControls {
  float roll = 0;      // -1 left to 1 right
  float pitch = 0;     // -1 nose down to 1 nose up
  float rudder = 0;    // -1 left to 1 right
  float throttle = 0;  // 0 to 1; 0 also brakes the wheels on the ground.
  float flaps = 0;     // Wanted position, 0 to 1
  bool wantsGear = true;
  bool hasTrimHelp = true;  // Trims by itself so that the centered stick keeps the present path, as an autopilot would.
};

// What the model needs to know about its surroundings.
struct Surroundings {
  std::function<float(float x, float z)> groundHeight;
  std::function<bool(float x, float z)> isHard;   // Runways roll better than grass.
  std::function<bool(float x, float z)> isWater;
  Vec3 wind;             // The speed of the air
  float turbulence = 0;  // m/s
};

enum class CrashCause : uint8_t { None, HardLanding, Terrain, Water, Overload };

// Rigid-body flight with forces from lift, drag, thrust, gravity and the ground, computed in small steps.
class FlightModel {
 public:
  explicit FlightModel(const AircraftType& chosen) : type(&chosen) { fuel = chosen.fuel; }
  FlightModel() : FlightModel(aircraftTypes().front()) {}

  void place(Vec3 where, float heading, const Surroundings& around);     // Standing on its wheels
  void launch(Vec3 where, float heading, float airspeed);                // In the air
  void step(const FlightControls& controls, const Surroundings& around, float dt);

  const AircraftType& aircraft() const { return *type; }
  float airspeed() const { return airVelocity.length(); }
  float angleOfAttack() const { return attack; }
  float sideslip() const { return slip; }
  float loadFactor() const { return load; }  // In g
  float liftCoefficient(float angle, float flapPosition) const;
  bool isStalled() const { return !isOnGround && attack > stallAngleNow(); }
  bool isNearStall() const { return !isOnGround && attack > stallAngleNow() - 0.05f; }
  float stallAngleNow() const { return type->stallAngle - 0.035f * flaps; }
  float heading() const { return attitude.heading(); }
  float wheelsBelow() const { return type->length * 0.11f + 0.5f; }  // From the center of mass to the wheels
  float wheelTrack() const { return type->span * 0.15f + 0.7f; }     // Half the distance between the main wheels
  float mechanicalEnergy() const;  // Per kilogram, for tests

  Vec3 position, velocity;
  Rotation attitude;
  Vec3 spin;           // Radians per second about the aircraft's own axes
  float power = 0;     // Follows the throttle with a delay.
  float flaps = 0;
  float gear = 1;      // 1 is down.
  float fuel = 0;
  float damage = 0;    // 0 to 1; reduces power, and 1 is the end.
  bool isOnGround = false;
  float touchdownSpeed = 0;  // Vertical speed of the last touchdown, positive downwards
  int touchdowns = 0;
  CrashCause crash = CrashCause::None;

 private:
  void substep(const FlightControls& controls, const Surroundings& around, float dt);
  void applyGround(const FlightControls& controls, const Surroundings& around, Vec3& force, Vec3& torque, float dt);

  const AircraftType* type;
  Vec3 airVelocity;
  Vec3 gust, gustGoal;
  float gustLeft = 0;
  float attack = 0, slip = 0, load = 1, trim = 0.03f;
  float airborneFor = 0;
  uint32_t dice = 12345;
};

}  // namespace cyborg
