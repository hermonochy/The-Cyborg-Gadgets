#pragma once

#include <algorithm>
#include <array>
#include <string>
#include <vector>

#include "../../graphics/Vectors.h"
#include "../framework/GameTools.h"

namespace cyborg {

// A war for a continent. Provinces border on each other, earn money and train troops; armies march between neighbours
// all the time, along standing orders that stay in force until they are changed.
class TerritoryModel {
 public:
  static constexpr int columns = 46, rows = 42, mostRealms = 5, free = -1;

  enum class Land : uint8_t { Plain, Hills, Forest, City };
  enum class Doctrine : uint8_t { Balance, Assault, Defence, Economy };

  struct Province {
    std::string name;
    Vec2 center;                  // In cells
    Land land = Land::Plain;
    int size = 0;                 // Cells
    int owner = free;
    float troops = 0;
    float walls = 0;              // 0 to 3 levels of fortification
    float works = 0;              // 0 to 3 levels of roads and farms
    int order = -1;               // The neighbour to which the troops march
    std::vector<int> neighbours;
    float unrest = 0;             // After a conquest; nothing is trained until it has settled.
  };
  struct Realm {
    std::string name;
    int capital = 0;
    float gold = 80;
    Doctrine doctrine = Doctrine::Balance;
    float changing = 0;           // Seconds until the doctrine may change again
    bool isAlive = true, isPlayed = false;
    float thinks = 0, boldness = 1;
  };

  void create(uint32_t seed, int realmCount, bool hasPlayer, float skill);
  void step(float dt);

  bool setOrder(int from, int to);         // The same order again cancels it.
  bool build(int province, bool isWall);
  float buildCost(int province, bool isWall) const;
  bool setDoctrine(int realm, Doctrine doctrine);

  float income(int realm) const;           // Gold per second
  float upkeep(int realm) const;
  float training(const Province& province) const;  // Troops per second
  float defence(const Province& province) const;   // What one defender is worth
  float attack(int realm) const;                   // What one attacker is worth
  float troops(int realm) const;
  int provincesOf(int realm) const;
  int winner() const;                      // Holds two thirds of the land, or is alone
  int provinceAt(int column, int row) const { return column >= 0 && row >= 0 && column < columns && row < rows ? cells[static_cast<size_t>(row * columns + column)] : -1; }

  std::vector<Province> provinces;
  std::vector<Realm> realms;
  std::array<int8_t, columns * rows> cells{};  // The province of each cell; -1 is the sea.
  std::vector<std::string> news;
  float seconds = 0, skill = 1;
  uint32_t mapSeed = 1;
  GameRandom random;

 private:
  void drawMap(uint32_t seed);
  void think(int number);
  float pressure(int province) const;      // Enemy troops in the neighbourhood

  struct March {
    int from, to;
    float troops;
  };
  std::vector<March> marches;  // Kept, so that nothing is allocated in every step.
};

}  // namespace cyborg
