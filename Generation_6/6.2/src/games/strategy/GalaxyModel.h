#pragma once

#include <array>
#include <string>
#include <vector>

#include "../../graphics/Vectors.h"
#include "../framework/GameTools.h"

namespace cyborg {

// A war for a galaxy that goes on by itself: stars yield credits and ships, fleets cross space, empires make and break
// treaties, and distant worlds rise up against rulers they are tired of. Nothing here knows about the screen.
class GalaxyModel {
 public:
  static constexpr int mostEmpires = 5, neutral = -1, rebels = -2;
  static constexpr float width = 366, height = 330;  // The map in its own units; one unit is one pixel.

  enum class Character : uint8_t { Conqueror, Settler, Guardian, Diplomat };
  enum class Relation : uint8_t { War, Peace, Alliance };
  enum class Focus : uint8_t { Ships, Credits };

  struct Star {
    Vec2 at;
    std::string name;
    float size = 1;      // 0.6 to 1.8; what it can yield
    int owner = neutral;
    float ships = 0;
    int level = 1;       // 1 to 5
    Focus focus = Focus::Ships;
    float loyalty = 1;   // 0 to 1; at 0 it rebels.
    // A battle that is being fought here
    int attacker = neutral;
    float attackers = 0;
  };
  struct Fleet {
    int owner = 0, from = 0, to = 0;
    float ships = 0;
    float travelled = 0, distance = 1;
  };
  struct Empire {
    std::string name;
    Character character = Character::Conqueror;
    float credits = 60;
    int capital = 0;
    bool isAlive = true;
    bool isPlayed = false;  // By the player, not by the computer
    float thinks = 0;
    std::array<Relation, mostEmpires> relations{};
    std::array<float, mostEmpires> trust{};   // -1 to 1
  };
  struct Offer {  // From another empire to the player
    int from = -1;
    Relation relation = Relation::Peace;
    float left = 0;
  };

  void create(uint32_t seed, int starCount, int empireCount, bool hasPlayer, float skill);
  void step(float dt);

  bool send(int from, int to, float share);  // Orders of the player and of the computer go the same way.
  bool upgrade(int star);
  float upgradeCost(int star) const { return 40.0f * static_cast<float>(stars[static_cast<size_t>(star)].level * stars[static_cast<size_t>(star)].level); }
  bool propose(int from, int to, Relation relation);  // True if the other side agrees at once.
  void declareWar(int from, int to);
  void answerOffer(bool accepts);

  float income(int empire) const;       // Credits per second
  float shipRate(const Star& star) const;
  float strength(int empire) const;     // All ships, in the stars and under way
  int starsOf(int empire) const;
  float defenceOf(const Star& star) const { return 1.15f + 0.12f * static_cast<float>(star.level); }
  Relation relation(int a, int b) const { return a < 0 || b < 0 ? Relation::War : a == b ? Relation::Alliance : empires[static_cast<size_t>(a)].relations[static_cast<size_t>(b)]; }
  int winner() const;  // The empire that has won, alone or with its allies; -1 while it is undecided.

  std::vector<Star> stars;
  std::vector<Fleet> fleets;
  std::vector<Empire> empires;
  Offer offer;
  float seconds = 0;
  float skill = 1;
  std::vector<std::string> news;  // Taken by the game to be shown

  GameRandom random;

 private:
  void setRelation(int a, int b, Relation relation);
  void arrive(const Fleet& fleet);
  void fight(Star& star, int index, float dt);
  void capture(Star& star, int index, int owner, float ships);
  void think(int number);
  void beDiplomatic(int number);
  float threatTo(int star) const;  // Hostile ships that could reach it soon
  void report(int about, std::string text);
};

}  // namespace cyborg
