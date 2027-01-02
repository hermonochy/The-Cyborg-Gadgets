#pragma once

#include <map>

#include "../../src/games/framework/GameSession.h"
#include "../host/HostState.h"
#include "Bench.h"
#include "Check.h"

inline Bench& gameServices() {
  static Bench& bench = newBench();
  return bench;
}

// Runs a game without a screen, as fast as the PC can.
struct GameBench {
  std::map<std::string, int> options;
  std::string ownContent;  // What the player's own level file holds, if anything.
  GameAudio audio{gameServices().audio};
  GameSession session;
  GameRandom player;
  std::vector<uint16_t> pixels;
  Vec2 finger;
  int fingerSteps = 0;
  Vec2 lean, leanGoal;

  explicit GameBench(const GameInfo& info, uint32_t seed = 1) : session(info, audio, setup(info, seed)), player(seed * 7919) {
    pixels.resize(static_cast<size_t>(session.width()) * session.height());
    for (const GameOption& option : info.options) options.emplace(option.key, option.initial);
  }

  GameSession::Setup setup(const GameInfo& info, uint32_t seed) {
    (void)info;
    return {[this](const char* key) { return options.count(key) ? options[key] : 0; }, [this](const char*, AssetPlace place) { return place == AssetPlace::Card ? ownContent : std::string(); }, seed};
  }

  Game& game() { return session.running(); }
  template <typename T>
  T& as() {
    return static_cast<T&>(session.running());
  }

  void run(float seconds) {
    const int steps = static_cast<int>(seconds / session.stepSeconds() + 0.5f);
    for (int step = 0; step < steps && !game().isOver(); ++step) session.step();
  }

  void press(float x, float y) { session.touches().press({x, y}); }
  void release() { session.touches().release(); }
  void tap(float x, float y) {
    press(x, y);
    session.step();
    release();
    session.step();
  }
  void hold(float x, float y, float seconds) {
    press(x, y);
    run(seconds);
    release();
    if (!game().isOver()) session.step();
  }
  void drag(Vec2 from, Vec2 to, float seconds) {
    press(from.x, from.y);
    const int steps = std::max(1, static_cast<int>(seconds / session.stepSeconds()));
    for (int step = 1; step <= steps && !game().isOver(); ++step) {
      session.touches().move(mix(from, to, static_cast<float>(step) / static_cast<float>(steps)));
      session.step();
    }
    release();
    if (!game().isOver()) session.step();
  }

  void setTilt(float steer, float pull) {
    // Held upright towards the wearer, then leant; see the axes in Imu.h.
    const float roll = steer * 0.5f, pitch = 0.8f + pull * 0.5f;
    lean = {roll, pitch};
  }

  void playAtRandom(float seconds) {
    const auto w = static_cast<float>(session.width()), h = static_cast<float>(session.height());
    const int steps = static_cast<int>(seconds / session.stepSeconds());
    for (int step = 0; step < steps && !game().isOver(); ++step) {
      if (fingerSteps == 0) {
        fingerSteps = player.whole(3, 70);
        if (player.chance(0.75f)) {
          finger = {player.between(0, w), player.between(0, h)};
          session.touches().press(finger);
        } else {
          session.touches().release();
        }
      } else {
        --fingerSteps;
        if (player.chance(0.7f)) {
          finger = {std::clamp(finger.x + player.between(-12, 12), 0.0f, w), std::clamp(finger.y + player.between(-12, 12), 0.0f, h)};
          session.touches().move(finger);
        }
      }
      if (player.chance(0.02f)) leanGoal = {player.between(-0.6f, 0.6f), player.between(-0.6f, 0.6f)};
      lean = mix(lean, leanGoal, 0.05f);
      const Vector3 up = {std::sin(0.8f + lean.y) * std::cos(lean.x), -std::sin(lean.x), -std::cos(0.8f + lean.y) * std::cos(lean.x)};
      session.services().tilt.follow({{up.x, up.y, up.z}, true, true, true}, session.stepSeconds());
      session.step();
    }
  }

  void draw() {
    // Guard rows show whether anything is drawn outside.
    std::vector<uint16_t> guarded(pixels.size() + 2 * static_cast<size_t>(session.width()), 0xABCD);
    Painter painter(guarded.data() + session.width(), session.width(), session.height());
    session.draw(painter);
    for (int index = 0; index < session.width(); ++index) {
      if (guarded[static_cast<size_t>(index)] != 0xABCD || guarded[guarded.size() - 1 - static_cast<size_t>(index)] != 0xABCD) {
        CHECK(!"drawn outside the picture");
        return;
      }
    }
    std::copy(guarded.begin() + session.width(), guarded.end() - session.width(), pixels.begin());
  }
};
