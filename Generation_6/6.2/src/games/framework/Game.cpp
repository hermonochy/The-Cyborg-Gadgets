#include "Game.h"

#include <algorithm>
#include <cstdio>

namespace cyborg {

namespace {

std::vector<GameInfo>& registry() {
  static std::vector<GameInfo> games;
  return games;
}

}  // namespace

GameRegistration::GameRegistration(GameInfo info) {
  std::vector<GameInfo>& games = registry();
  const auto comesBefore = [](const GameInfo& a, const GameInfo& b) { return a.category != b.category ? a.category < b.category : a.order < b.order; };
  games.insert(std::upper_bound(games.begin(), games.end(), info, comesBefore), std::move(info));
}

const std::vector<GameInfo>& GameRegistration::all() { return registry(); }

const GameInfo* GameRegistration::find(const std::string& id) {
  const auto found = std::find_if(registry().begin(), registry().end(), [&id](const GameInfo& item) { return id == item.id; });
  return found == registry().end() ? nullptr : &*found;
}

const char* nameOf(GameCategory category) {
  static constexpr const char* names[gameCategoryCount] = {"Arcade", "Action", "Racing", "Simulation", "Strategy", "Adventure", "Sports"};
  return names[static_cast<int>(category)];
}

std::string formatScore(ScoreKind kind, int score) {
  char text[32];
  switch (kind) {
    case ScoreKind::None:
      return "";
    case ScoreKind::Points:
      return std::to_string(score);
    case ScoreKind::Distance:
      score < 10000 ? snprintf(text, sizeof(text), "%d m", score) : snprintf(text, sizeof(text), "%.1f km", score / 1000.0);
      return text;
    case ScoreKind::Time:
      snprintf(text, sizeof(text), "%d:%02d.%02d", score / 60000, score / 1000 % 60, score / 10 % 100);
      return text;
    case ScoreKind::Strokes:
      return std::to_string(score) + (score == 1 ? " stroke" : " strokes");
  }
  return "";
}

std::string Game::asset(const char* fileName, const char* builtIn) const {
  const std::string own = services->readAsset ? services->readAsset(fileName) : "";
  return own.empty() ? builtIn : own;
}

void Game::drawHud(Painter& painter, const std::string& left, const std::string& right, uint16_t color) const {
  const int middle = width() / 2, gap = isCoarse() ? 18 : 34, top = isCoarse() ? 4 : 8;
  painter.text(middle - gap, top, left, smallFont(), color, Align::Right);
  painter.text(middle + gap, top, right, smallFont(), color);
}

}  // namespace cyborg
