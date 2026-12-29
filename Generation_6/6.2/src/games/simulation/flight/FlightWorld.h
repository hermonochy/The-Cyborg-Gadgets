#pragma once

#include <string>
#include <vector>

#include "../../../core/Memory.h"
#include "../../../graphics/Scene3D.h"
#include "../../framework/GameTools.h"
#include "FlightModel.h"

namespace cyborg {

struct Airport {
  std::string name;
  Vec3 center;            // On the runway
  float heading = 0;      // Of the runway, in radians; it can be used from both ends.
  float length = 1000, width = 30;
  Vec3 along() const { return {std::sin(heading), 0, std::cos(heading)}; }
};

struct Weather {
  const char* name;
  float wind, turbulence;  // m/s
  float sight;             // Metres
  uint32_t zenith, haze;
  float light;
  int clouds;              // Of 10
  Vec3 sun;
};
const std::vector<Weather>& weatherTypes();

// A landscape made from noise: 32 km on a side, repeating beyond that, with airports, villages, forests and clouds.
// The same seed always gives the same one.
class FlightWorld {
 public:
  static constexpr int cells = 256;
  static constexpr float cellSize = 125, period = cells * cellSize;

  void build(uint32_t seed, int weatherIndex);
  uint32_t seed() const { return builtFrom; }
  const Weather& weather() const { return weatherTypes()[static_cast<size_t>(weatherIndex)]; }

  float heightAt(float x, float z) const;
  bool isWater(float x, float z) const { return heightAt(x, z) < 0.05f; }
  const Airport* runwayAt(float x, float z) const;  // Null when the point is not on a runway.
  float updraft(Vec3 position) const;               // Rising air under the clouds, m/s
  Surroundings surroundings() const;                // Valid as long as this world is.
  Vec3 wind() const { return windSpeed; }

  const std::vector<Airport>& airports() const { return fields; }
  // The nearest copy of a place, since the landscape repeats.
  static Vec3 nearestCopy(Vec3 place, Vec3 seenFrom);
  int nearestAirport(Vec3 position, int except = -1) const;

  void draw(Scene3D& scene, float seconds) const;
  uint16_t groundColor() const { return average; }
  Scene3D::Look look() const;

 private:
  enum class Cover : uint8_t { Water, Beach, Field, Meadow, Forest, Rock, Snow, Village };
  int index(int x, int z) const { return (z & (cells - 1)) * cells + (x & (cells - 1)); }
  void raiseLand(uint32_t seed);
  void placeAirports(GameRandom& random);
  template <typename Visit>
  void aroundRunway(const Airport& field, Visit&& visit);
  void levelGround(const Airport& field);
  void clearApproach(const Airport& field);
  void paintLand(uint32_t seed);
  void drawTile(Scene3D& scene, int x, int z, int size) const;
  void drawCover(Scene3D& scene) const;
  void drawAirport(Scene3D& scene, const Airport& field, float seconds) const;
  void drawClouds(Scene3D& scene) const;

  LargeVector<float> heights;
  LargeVector<uint16_t> colors;
  LargeVector<Cover> covers;
  std::vector<Airport> fields;
  struct Cloud {
    Vec3 center;
    float size, lift;
  };
  std::vector<Cloud> clouds;
  uint32_t builtFrom = 0;
  int weatherIndex = 0;
  Vec3 windSpeed;
  uint16_t average = 0;
};

// The outer shape of each aircraft in aircraftTypes(), about its center of mass.
const Mesh& aircraftMesh(int type, bool hasGearDown);

}  // namespace cyborg
