#pragma once

#include <set>
#include <string>
#include <vector>

#include "../../core/System.h"
#include "Game.h"

namespace cyborg {

// The settings of the tilt control. Each game keeps its own.
const std::vector<GameOption>& tiltOptions();

// Everything about games that outlasts a session. Scores, settings and lists live in NVS; saved sessions, which can
// be larger, are documents on the internal flash.
class GameRecords {
 public:
  static constexpr size_t scoresPerGame = 5;

  struct Score {
    int32_t value = 0;
    uint16_t day = 0;      // Since 1970; zero while the clock was not set.
    uint16_t variant = 0;
  };

  explicit GameRecords(System& owner);
  static void eraseAll();  // Scores, settings and lists, for a factory reset.

  // Games with scoredBy keep a list for each choice of that option; variant is its index.
  int variant(const GameInfo& game) const { return game.scoredBy ? option(game, game.scoredBy) : 0; }
  std::vector<Score> scores(const GameInfo& game, int variant) const;  // Best first.
  // The place the score takes, from 1, or 0 if it is not among the best.
  int addScore(const GameInfo& game, int variant, int value);
  void clearScores(const GameInfo& game, int variant);

  int option(const GameInfo& game, const std::string& key) const;
  TiltSettings tiltSettings(const GameInfo& game) const;
  bool isTilted(const GameInfo& game) const;  // Whether the player has chosen the tilt control.
  void setOption(const GameInfo& game, const std::string& key, int value);

  std::vector<std::string> recent() const { return list("recent"); }
  void notePlayed(const GameInfo& game);
  std::vector<std::string> favourites() const { return list("favourites"); }
  bool isFavourite(const GameInfo& game) const;
  void setFavourite(const GameInfo& game, bool favourite);

  bool hasSession(const GameInfo& game) const;
  bool loadSession(const GameInfo& game, JsonDocument& document) const;
  void saveSession(const GameInfo& game, const JsonDocument& document);
  void dropSession(const GameInfo& game);
  // The game in play leaves word here how to store it, for the moment before the watch switches off.
  void setRunningSession(std::function<void()> store) { storeRunning = std::move(store); }
  void keepRunningSession() const {
    if (storeRunning) storeRunning();
  }

  bool showsPerformance() const;
  void setShowsPerformance(bool shown);

 private:
  std::vector<Score> allScores(const GameInfo& game) const;  // Of all variants, in one record: NVS is small.
  static void storeScores(const GameInfo& game, const std::vector<Score>& all);
  static std::string storeName(const GameInfo& game) { return std::string("game-") + game.id; }
  std::vector<std::string> list(const char* name) const;
  void setList(const char* name, const std::vector<std::string>& ids);

  System& system;
  std::set<std::string> sessions;  // Games with a saved session.
  std::function<void()> storeRunning;
};

}  // namespace cyborg
