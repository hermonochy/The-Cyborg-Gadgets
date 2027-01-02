#pragma once

#include <memory>

#include "../../core/App.h"
#include "../../games/framework/GameRecords.h"
#include "../../games/framework/GameSession.h"
#include "../../services/PowerService.h"
#include "../../ui/Widgets.h"

namespace cyborg {

// Plays one game over the whole screen. Its pictures go straight to the display; whenever something of the interface
// lies on top, such as a notification or the pause menu, they go through LVGL instead.
class GamePage : public Page {
 public:
  GamePage(GameRecords& gameRecords, const GameInfo& chosen, bool continuesSession);
  ~GamePage() override;

  std::string title() const override { return info.name; }
  bool isFullscreen() const override { return true; }
  void build() override;
  void onShow() override;
  void onHide() override;
  void onEvent(const Event& event) override;
  bool onBack() override;

  void keepSession();  // Stores the running game, if it can be stored and has moved on.

 private:
  enum class Phase : uint8_t { Broken, Running, Paused, Over };

  void begin(bool continuesSession);
  void run();
  void pause();
  void tick();
  bool isTakingNeutral() const;
  void present();
  void drawThroughInterface(lv_event_t* event);
  void drawExtras(Painter& painter) const;
  void handleTouch(lv_event_code_t code);
  void showPauseMenu();
  void showResult();
  void leave();

  GameRecords& records;
  const GameInfo& info;
  bool wantsSession;
  Phase phase = Phase::Broken;
  GameAudio audio;
  std::unique_ptr<GameSession> session;
  HeapArray<uint16_t> buffers[2];
  int front = 0;           // Shown, or on its way to the panel.
  bool hasNewFrame = false;  // Waiting in the other buffer.
  lv_image_dsc_t image{};
  lv_obj_t* stage = nullptr;
  PowerService::KeepAwake awake;

  int64_t tickedAtUs = 0;
  uint32_t touchedAtMs = 0;
  float holdSeconds = 0;   // Gives the player a moment before the game goes on.
  bool ignoresTouch = false;
  bool hasUnsavedProgress = false;
  int variant = 0;  // Of the option that the scores are kept by.

  bool showsPerformance = false;
  float averageStepMs = 0, averageDrawMs = 0, averageFrameMs = 0;
};

// Everything about a game before it starts.
class GameDetailPage : public Page {
 public:
  GameDetailPage(GameRecords& gameRecords, const GameInfo& chosen) : records(gameRecords), info(chosen) {}
  std::string title() const override { return info.name; }
  void build() override;
  void onShow() override { rebuild(); }

 private:
  void rebuild();
  void play(bool continuesSession);

  GameRecords& records;
  const GameInfo& info;
  lv_obj_t *list = nullptr, *star = nullptr;
};

class GameOptionsPage : public Page {
 public:
  GameOptionsPage(GameRecords& gameRecords, const GameInfo& chosen) : records(gameRecords), info(chosen) {}
  std::string title() const override { return "Settings"; }
  void build() override;

 private:
  void addOption(const char* icon, const std::string& key, const char* name, std::vector<std::string> choices);

  GameRecords& records;
  const GameInfo& info;
  lv_obj_t* list = nullptr;
};

// Shows what a game would get from the tilt control with the chosen settings.
class TiltTrialPage : public Page {
 public:
  TiltTrialPage(GameRecords& gameRecords, const GameInfo& chosen);
  std::string title() const override { return "Tilt control"; }
  void build() override;
  void onShow() override;
  void onHide() override;

 private:
  void tick();

  GameRecords& records;
  const GameInfo& info;
  TiltControl tilt;
  PowerService::KeepAwake awake;
  int64_t tickedAtUs = 0;
  lv_obj_t *field = nullptr, *ball = nullptr, *note = nullptr;
};

class GameControlsPage : public Page {
 public:
  explicit GameControlsPage(const GameInfo& chosen) : info(chosen) {}
  std::string title() const override { return "How to play"; }
  void build() override;

 private:
  const GameInfo& info;
};

}  // namespace cyborg
