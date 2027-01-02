#pragma once

#include <ArduinoJson.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "../../config/Icons.h"
#include "../../ui/Fonts.h"
#include "GameAudio.h"
#include "GameInput.h"
#include "GameTools.h"

namespace cyborg {

// Colours that belong together, for all games.
namespace paint {
inline constexpr uint16_t black = 0x0000, night = rgb(0x070B12), slate = rgb(0x1B2733), steel = rgb(0x4A5E6E), fog = rgb(0x9FB3BF), white = rgb(0xF2F6F8);
inline constexpr uint16_t cyan = rgb(0x22D3EE), blue = rgb(0x3B82F6), green = rgb(0x4ADE80), forest = rgb(0x1F7A45), yellow = rgb(0xFFE14A), amber = rgb(0xFFB52E);
inline constexpr uint16_t orange = rgb(0xFF8A3D), red = rgb(0xFF5D62), pink = rgb(0xF471B5), violet = rgb(0xA78BFA), brown = rgb(0x8B5E3C), sand = rgb(0xD9B88A);
}  // namespace paint

enum class GameCategory : uint8_t { Arcade, Action, Racing, Simulation, Strategy, Adventure, Sports };
inline constexpr int gameCategoryCount = 7;
const char* nameOf(GameCategory category);

enum class ScoreKind : uint8_t {
  None,
  Points,    // More is better.
  Distance,  // Metres; more is better.
  Time,      // Milliseconds; less is better.
  Strokes,   // Less is better.
};
std::string formatScore(ScoreKind kind, int score);

// How the game uses the screen. It is fixed while the game runs; the watch does not turn the picture meanwhile.
struct GameView {
  bool isWide = false;
  int scale = 1;           // 2 draws at half the resolution, which leaves four times as much time for each pixel.
  int stepsPerSecond = 60; // Simulation steps, whatever the frame rate is.
};

// A setting that the player can change. Its value is the index of the choice.
struct GameOption {
  const char* key;  // At most 10 characters.
  const char* name;
  std::vector<const char*> choices;
  int initial = 0;
};

class Game;

struct GameInfo {
  const char* id;           // At most 10 characters; names its scores, settings and saved session.
  const char* name;
  const char* icon;
  GameCategory category;
  int order;                // Within the category.
  const char* description;
  const char* controls;     // How to play, in a few sentences.
  ScoreKind scoreKind = ScoreKind::Points;
  GameView view = {};
  bool usesTilt = false;    // Adds the settings of the tilt control.
  bool canSave = false;     // Its session is kept when the player leaves.
  std::vector<GameOption> options = {};
  std::function<std::unique_ptr<Game>()> create;
  const char* scoredBy = nullptr;  // The key of an option, such as the track, whose choices each have their own scores.
  TiltProfile tilt = {};
};

// Where a game looks for its levels, in this order.
enum class AssetPlace : uint8_t { Card, Internal, Firmware };

// What the framework provides to a running game.
struct GameServices {
  int width = 0;
  int height = 0;
  GameTouch touch;          // Fresh for every step.
  TiltControl tilt;
  GameAudio* audio = nullptr;
  GameRandom random;
  std::function<int(const char* key)> option;
  std::function<std::string(const char* fileName, AssetPlace place)> readAsset;  // Empty when there is no such file.
};

// Base class of all games. The framework calls start(), then update() at a fixed rate and draw() for each picture.
// All calls come from one task, so a game needs no locks.
class Game {
 public:
  virtual ~Game() = default;

  virtual void start() = 0;           // Begins afresh; also called for a restart.
  virtual void update(float dt) = 0;  // One simulation step; dt is always the same.
  virtual void draw(Painter& painter) = 0;

  virtual void save(JsonObject) const {}
  virtual bool load(JsonObjectConst) { return false; }  // After start(). False when the saved session is not usable.
  virtual void onPause() {}
  virtual void onResume() {}
  virtual std::string statusLine() const { return ""; }  // Shown in the pause menu.

  bool isOver() const { return over; }
  int score() const { return points; }
  const std::string& verdict() const { return headline; }

 protected:
  int width() const { return services->width; }
  int height() const { return services->height; }
  const GameTouch& touch() const { return services->touch; }
  TiltControl& tilt() { return services->tilt; }
  GameAudio& audio() { return *services->audio; }
  GameRandom& random() { return services->random; }
  int option(const char* key) const { return services->option(key); }
  // A text file from the folder Games/<id>. The player's own on the card comes first, then the one on internal storage and
  // finally the one in the firmware, until accept() can use one.
  void loadAsset(const char* fileName, const std::function<bool(const std::string& text)>& accept) const;
  static std::vector<std::string> levelsIn(const std::string& text);  // The parts between lines that begin with "---".

  void setScore(int value) { points = value; }
  void addScore(int amount) { points += amount; }
  void finish(std::string text) {  // Ends the session. The framework shows the text and the scores.
    if (over) return;
    over = true;
    headline = std::move(text);
  }

  // Two short texts on either side of the pause button, clear of the rounded corners.
  void drawHud(Painter& painter, const std::string& left, const std::string& right, uint16_t color = 0xFFFF) const;
  const lv_font_t* smallFont() const { return isCoarse() ? fonts::tiny : fonts::caption; }
  const lv_font_t* largeFont() const { return isCoarse() ? fonts::caption : fonts::title; }
  bool isCoarse() const { return services->width < 300; }

 private:
  friend class GameSession;
  GameServices* services = nullptr;
  int points = 0;
  bool over = false;
  std::string headline;
};

// A namespace-scope constant of this type in the game's own source file is all the registration there is.
class GameRegistration {
 public:
  explicit GameRegistration(GameInfo info);
  static const std::vector<GameInfo>& all();  // By category and order.
  static const GameInfo* find(const std::string& id);
};

}  // namespace cyborg
