#pragma once

#include "Game.h"

namespace cyborg {

// Runs one game: turns passing time into simulation steps and hands touches and tilt to each of them. Knows nothing
// of screens, so tests can play a game with it at any speed.
class GameSession {
 public:
  struct Setup {
    std::function<int(const char* key)> option;
    std::function<std::string(const char* fileName, AssetPlace place)> readAsset;  // Card and internal storage.
    uint32_t seed = 1;
  };

  GameSession(const GameInfo& game, GameAudio& audio, Setup setup);

  void start();
  bool load(JsonObjectConst saved) { return game->load(saved); }
  void save(JsonObject target) const { game->save(target); }

  int advance(float seconds);  // Returns how many steps it took.
  void step();
  void draw(Painter& painter) { game->draw(painter); }

  Game& running() { return *game; }
  const Game& running() const { return *game; }
  GameServices& services() { return provided; }
  TouchTracker& touches() { return tracker; }
  int width() const { return provided.width; }
  int height() const { return provided.height; }
  float stepSeconds() const { return 1.0f / static_cast<float>(info.view.stepsPerSecond); }

 private:
  const GameInfo& info;
  std::unique_ptr<Game> game;
  GameServices provided;
  TouchTracker tracker;
  float waiting = 0;
  uint32_t seed;
};

}  // namespace cyborg
