#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "../../../graphics/Vectors.h"

namespace cyborg {

// Space is measured in kilometres and seconds. Positions need double precision: a docking port is a few metres wide and
// a moon's orbit ten thousand kilometres.
struct Place {
  double x = 0;
  double y = 0;
  constexpr Place operator+(Place other) const { return {x + other.x, y + other.y}; }
  constexpr Place operator-(Place other) const { return {x - other.x, y - other.y}; }
  constexpr Place operator*(double factor) const { return {x * factor, y * factor}; }
  Place& operator+=(Place other) { return x += other.x, y += other.y, *this; }
  Vec2 near() const { return {static_cast<float>(x), static_cast<float>(y)}; }  // For differences, where float is enough
};
inline Place toPlace(Vec2 value) { return {value.x, value.y}; }

struct Body {
  std::string name;
  int parent = -1;             // The index of what it orbits
  float gravity = 0;           // Its mass times the constant of gravitation, km^3/s^2. A station has none.
  float radius = 1;
  double orbit = 0;            // Radius of its circular orbit
  double phase = 0;            // Angle at time 0
  double rate = 0;             // Radians per second along the orbit
  float airHeight = 0;         // Where the atmosphere ends; 0 without one
  double spin = 0;             // Radians per second about itself
  uint16_t color = 0;
  float reach = 0;             // Within this distance its gravity counts most.
  bool isStation() const { return gravity == 0; }
};

class SpaceSystem {
 public:
  static SpaceSystem home();
  static SpaceSystem random(uint32_t seed);

  const std::vector<Body>& bodies() const { return all; }
  const Body& body(int index) const { return all[static_cast<size_t>(index)]; }
  Place position(int index, double time) const;
  Place velocity(int index, double time) const;
  // Where all bodies are at one moment. The rough kind is good to a few metres and much quicker, for predictions.
  struct Moment {
    std::array<Place, 8> places;
    double time = 0;
  };
  void look(double time, bool isRough, Moment& moment) const;
  Vec2 pull(Place at, const Moment& moment) const;  // Acceleration by gravity, km/s^2
  int dominant(Place at, double time) const;   // The body whose gravity rules there; never a station
  int station() const;                         // -1 if there is none

 private:
  void add(Body body);
  std::vector<Body> all;
};

// The ellipse or hyperbola that an object would follow around one body alone.
struct Orbit {
  float lowest = 0, highest = 0;  // Distances from the body's center; highest is infinite for an open orbit.
  float eccentricity = 0;
  float energy = 0;
  float period = 0;               // 0 for an open orbit
  float toLowest = 0, toHighest = 0;  // Seconds
  float lowestAngle = 0;
  bool isClockwise = false;
  bool isClosed() const { return energy < 0; }
  static Orbit of(Vec2 position, Vec2 velocity, float gravity);
};

// How to reach a body on a higher or lower circular orbit with the least fuel: one burn now and a half ellipse.
struct Transfer {
  float burn = 0;       // km/s along the flight; negative against it
  float wait = 0;       // Seconds until the right moment
  float travel = 0;     // Seconds under way
  bool isPossible = false;
};

enum class SpaceEnd : uint8_t { None, Impact, Overload };

class Spacecraft {
 public:
  static constexpr float dryMass = 4, tank = 16;     // Tonnes
  static constexpr float exhaust = 3.5f;             // km/s
  static constexpr float force = 0.32f;              // Tonnes * km/s^2, that is 320 kN
  static constexpr float strongest = 0.025f;         // The engine throttles down to stay below this acceleration.

  void placeOn(const SpaceSystem& system, int body, double angle, double time);
  void placeInOrbit(const SpaceSystem& system, int body, float height, double angle, double time);
  void advance(const SpaceSystem& system, double seconds);  // In steps as large as accuracy allows

  float speedLeft() const { return exhaust * std::log((dryMass + fuel) / dryMass); }  // What the fuel is good for, km/s
  float mass() const { return dryMass + fuel; }
  float acceleration() const { return fuel > 0 ? std::min(force / mass(), strongest) * throttle : 0; }
  bool isLanded() const { return landedOn >= 0; }
  float altitude(const SpaceSystem& system, int body) const { return (position - system.position(body, time)).near().length() - system.body(body).radius; }
  Orbit orbitAround(const SpaceSystem& system, int body) const;
  Transfer transferTo(const SpaceSystem& system, int target) const;

  double time = 0;
  Place position, velocity;
  float angle = 0;         // Where the nose points to
  float throttle = 0;
  Vec2 nudge;              // Small thrusters for docking, km/s^2
  float fuel = tank;
  bool hasParachute = false;  // Open
  int landedOn = -1;
  double landedAngle = 0;  // On the ground, relative to the body's own rotation
  float touchdownDown = 0, touchdownAside = 0;  // km/s at the last contact
  float strain = 0;        // g, from thrust and air
  bool isForecast = false; // Trades accuracy for speed
  SpaceEnd end = SpaceEnd::None;

 private:
  Vec2 pushes(const SpaceSystem& system, const SpaceSystem::Moment& now);  // Air and engine
  void touchGround(const SpaceSystem& system, int body);
};

}  // namespace cyborg
