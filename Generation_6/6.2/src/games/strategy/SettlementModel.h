#pragma once

#include <array>
#include <string>
#include <vector>

#include "../framework/GameTools.h"

namespace cyborg {

// A village and what it lives on. People need homes, food, warmth in winter and reasons to stay; everything they make
// takes workers, and there are never enough of them.
class SettlementModel {
 public:
  static constexpr int columns = 12, rows = 10, seasonSeconds = 32;

  enum class Ground : uint8_t { Grass, Fertile, Forest, Rock, Water };
  enum class Kind : uint8_t { None, House, Farm, Fisher, Woodcutter, Quarry, Workshop, Market, Granary, Healer, School, Tavern, Watchtower };
  static constexpr int kindCount = 13;
  enum class Good : uint8_t { Food, Wood, Stone, Tools, Gold };
  static constexpr int goodCount = 5;
  enum class Season : uint8_t { Spring, Summer, Autumn, Winter };

  struct KindInfo {
    const char* name;
    const char* effect;
    std::array<int, goodCount> cost;
    int workers;
    int needsPeople;  // Unlocked once the village has had this many
  };
  static const KindInfo& infoOf(Kind kind);

  struct Building {
    int x = 0, y = 0;
    Kind kind = Kind::None;
    int level = 1;        // 1 to 3
    int workers = 0;
    float progress = 0;   // While being built, 0 to 1
    bool isBurning = false;
    bool isDone() const { return progress >= 1; }
  };

  // Something that asks for a decision
  struct Question {
    std::string text;
    std::array<std::string, 2> answers;
    int id = -1;
    int amount = 0;
    float left = 0;       // Seconds until the second answer is taken
  };

  void create(uint32_t seed, float difficulty);
  void step(float dt);

  bool canBuild(Kind kind, int x, int y) const;       // The place fits, whether or not it can be paid for
  bool canPay(const std::array<float, goodCount>& cost) const;
  std::array<float, goodCount> costOf(Kind kind, int level) const;
  bool build(Kind kind, int x, int y);
  bool improve(int building);
  void remove(int building);
  int buildingAt(int x, int y) const;
  bool isOpen(int x, int y) const;                    // Within the village's land
  float landCost() const { return 45.0f * static_cast<float>(land * land); }
  bool buyLand();
  void answer(int choice);

  Season season() const { return static_cast<Season>(static_cast<int>(seconds / seasonSeconds) % 4); }
  int year() const { return static_cast<int>(seconds / (4 * seasonSeconds)) + 1; }
  float seasonShare() const { return std::fmod(seconds, static_cast<float>(seasonSeconds)) / seasonSeconds; }
  int housing() const;
  int storage() const;                                // For each good
  int count(Kind kind) const;                         // Finished ones
  int levels(Kind kind) const;                        // The sum of their levels
  float defence() const { return 6.0f * static_cast<float>(levels(Kind::Watchtower)) + static_cast<float>(people) * 0.06f; }
  float foodNeeded() const { return static_cast<float>(people) * 0.042f; }  // Per second
  float makes(Good good) const { return making[static_cast<size_t>(good)]; }  // Per second, over the last moments
  int idle() const;

  std::array<Ground, columns * rows> ground{};
  std::vector<Building> buildings;
  std::array<float, goodCount> stock{};
  std::array<float, goodCount> making{};
  int people = 6, mostPeople = 6;
  float happiness = 0.6f, health = 0.9f;
  int tax = 1;       // 0 low, 1 normal, 2 high
  int land = 1;      // How far the village reaches
  float seconds = 0, difficulty = 1;
  Question question;
  std::vector<std::string> news;
  uint32_t mapSeed = 1;
  GameRandom random;

 private:
  void assignWorkers();
  void work(float dt);
  void live(float dt);
  void happen();
  void ask(int id, std::string text, std::string first, std::string second, int amount = 0);
  void say(std::string text) {
    if (news.size() < 5) news.push_back(std::move(text));
  }
  int near(int x, int y, Ground kind) const;          // How many such places lie around

  float growth = 0, hunger = 0, cold = 0, nextEvent = 40, mood = 0;  // mood: passing effects of events
  float burning = 0;
};

}  // namespace cyborg
