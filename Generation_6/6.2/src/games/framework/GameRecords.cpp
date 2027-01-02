#include "GameRecords.h"

#include <Preferences.h>

#include <algorithm>

namespace cyborg {

namespace {

constexpr const char* scoreSpace = "gamescores";
constexpr const char* optionSpace = "gameoptions";
constexpr const char* listSpace = "gamelists";
constexpr size_t recentGames = 4;

// NVS names have at most 15 characters.
std::string optionName(const GameInfo& game, const std::string& key) { return std::string(game.id).substr(0, 7) + "." + key.substr(0, 7); }

}  // namespace

GameRecords::GameRecords(System& owner) : system(owner) {
  for (const GameInfo& game : GameRegistration::all()) {
    if (game.canSave && system.store.contains(storeName(game).c_str())) sessions.insert(game.id);
  }
}

void GameRecords::eraseAll() {
  for (const char* space : {scoreSpace, optionSpace, listSpace}) {
    Preferences preferences;
    if (!preferences.begin(space, false)) continue;
    preferences.clear();
    preferences.end();
  }
}

std::vector<GameRecords::Score> GameRecords::allScores(const GameInfo& game) const {
  std::vector<Score> result;
  Preferences preferences;
  if (!preferences.begin(scoreSpace, true)) return result;
  const size_t bytes = preferences.isKey(game.id) ? preferences.getBytesLength(game.id) : 0;
  if (bytes > 0 && bytes % sizeof(Score) == 0 && bytes <= 16 * scoresPerGame * sizeof(Score)) {
    result.resize(bytes / sizeof(Score));
    preferences.getBytes(game.id, result.data(), bytes);
  }
  preferences.end();
  return result;
}

void GameRecords::storeScores(const GameInfo& game, const std::vector<Score>& all) {
  Preferences preferences;
  if (!preferences.begin(scoreSpace, false)) return;
  if (all.empty()) {
    preferences.remove(game.id);
  } else {
    preferences.putBytes(game.id, all.data(), all.size() * sizeof(Score));
  }
  preferences.end();
}

std::vector<GameRecords::Score> GameRecords::scores(const GameInfo& game, int variant) const {
  std::vector<Score> result = allScores(game);
  result.erase(std::remove_if(result.begin(), result.end(), [variant](const Score& score) { return score.variant != variant; }), result.end());
  return result;
}

int GameRecords::addScore(const GameInfo& game, int variant, int value) {
  if (game.scoreKind == ScoreKind::None) return 0;
  const bool lessIsBetter = game.scoreKind == ScoreKind::Time || game.scoreKind == ScoreKind::Strokes;
  if (!lessIsBetter && value <= 0) return 0;
  std::vector<Score> best = scores(game, variant), all = allScores(game);
  const auto position = std::find_if(best.begin(), best.end(), [&](const Score& other) { return lessIsBetter ? value < other.value : value > other.value; });
  const auto place = static_cast<size_t>(position - best.begin());
  if (place >= scoresPerGame) return 0;
  const uint16_t day = system.time.isTrusted() ? static_cast<uint16_t>(system.time.nowUtc() / secondsPerDay) : 0;
  best.insert(position, {value, day, static_cast<uint16_t>(variant)});
  if (best.size() > scoresPerGame) best.resize(scoresPerGame);
  all.erase(std::remove_if(all.begin(), all.end(), [variant](const Score& score) { return score.variant == variant; }), all.end());
  all.insert(all.end(), best.begin(), best.end());
  storeScores(game, all);
  return static_cast<int>(place) + 1;
}

void GameRecords::clearScores(const GameInfo& game, int variant) {
  std::vector<Score> all = allScores(game);
  all.erase(std::remove_if(all.begin(), all.end(), [variant](const Score& score) { return score.variant == variant; }), all.end());
  storeScores(game, all);
}

const std::vector<GameOption>& tiltOptions() {
  static const std::vector<GameOption> options = {{"gain", "Sensitivity", {"Very low", "Low", "Normal", "High", "Very high"}, 2},
                                                  {"rest", "Dead zone", {"None", "Small", "Normal", "Large"}, 2},
                                                  {"calm", "Smoothing", {"Little", "Normal", "Strong"}, 1},
                                                  {"sides", "Left and right", {"Normal", "Reversed"}},
                                                  {"invert", "Forward and back", {"Normal", "Reversed"}}};
  return options;
}

TiltSettings GameRecords::tiltSettings(const GameInfo& game) const {
  static constexpr float sensitivities[] = {0.55f, 0.75f, 1, 1.35f, 1.8f}, deadZones[] = {0, 0.05f, 0.1f, 0.18f}, smoothing[] = {0.5f, 1, 2};
  TiltSettings settings;
  settings.sensitivity = sensitivities[option(game, "gain")];
  settings.deadZone = deadZones[option(game, "rest")];
  settings.smoothness = smoothing[option(game, "calm")];
  settings.invertsSteer = option(game, "sides") == 1;
  settings.invertsPitch = option(game, "invert") == 1;
  settings.profile = game.tilt;
  return settings;
}

bool GameRecords::isTilted(const GameInfo& game) const {
  if (!game.usesTilt) return false;
  for (const GameOption& item : game.options) {
    if (std::string(item.key) == "control") return std::string(item.choices[static_cast<size_t>(option(game, item.key))]).find("ilt") != std::string::npos;
  }
  return true;
}

int GameRecords::option(const GameInfo& game, const std::string& key) const {
  int value = 0, choices = 1;
  for (const std::vector<GameOption>* list : {&game.options, &tiltOptions()}) {
    for (const GameOption& item : *list) {
      if (key != item.key) continue;
      value = item.initial;
      choices = static_cast<int>(item.choices.size());
    }
  }
  Preferences preferences;
  if (preferences.begin(optionSpace, true)) {
    const std::string name = optionName(game, key);
    if (preferences.isKey(name.c_str())) value = preferences.getUShort(name.c_str());
    preferences.end();
  }
  return std::clamp(value, 0, choices - 1);
}

void GameRecords::setOption(const GameInfo& game, const std::string& key, int value) {
  Preferences preferences;
  if (!preferences.begin(optionSpace, false)) return;
  preferences.putUShort(optionName(game, key).c_str(), static_cast<uint16_t>(value));
  preferences.end();
}

std::vector<std::string> GameRecords::list(const char* name) const {
  std::vector<std::string> ids;
  Preferences preferences;
  if (!preferences.begin(listSpace, true)) return ids;
  std::string text = preferences.isKey(name) ? preferences.getString(name).c_str() : "";
  preferences.end();
  while (!text.empty()) {
    const size_t comma = text.find(',');
    const std::string id = text.substr(0, comma);
    if (GameRegistration::find(id)) ids.push_back(id);
    text = comma == std::string::npos ? "" : text.substr(comma + 1);
  }
  return ids;
}

void GameRecords::setList(const char* name, const std::vector<std::string>& ids) {
  std::string text;
  for (const std::string& id : ids) text += (text.empty() ? "" : ",") + id;
  Preferences preferences;
  if (!preferences.begin(listSpace, false)) return;
  preferences.putString(name, text.c_str());
  preferences.end();
}

void GameRecords::notePlayed(const GameInfo& game) {
  std::vector<std::string> ids = recent();
  if (!ids.empty() && ids.front() == game.id) return;
  ids.erase(std::remove(ids.begin(), ids.end(), std::string(game.id)), ids.end());
  ids.insert(ids.begin(), game.id);
  if (ids.size() > recentGames) ids.resize(recentGames);
  setList("recent", ids);
}

bool GameRecords::isFavourite(const GameInfo& game) const {
  const std::vector<std::string> ids = favourites();
  return std::find(ids.begin(), ids.end(), std::string(game.id)) != ids.end();
}

void GameRecords::setFavourite(const GameInfo& game, bool favourite) {
  std::vector<std::string> ids = favourites();
  ids.erase(std::remove(ids.begin(), ids.end(), std::string(game.id)), ids.end());
  if (favourite) ids.push_back(game.id);
  setList("favourites", ids);
}

bool GameRecords::hasSession(const GameInfo& game) const { return sessions.count(game.id) > 0; }

bool GameRecords::loadSession(const GameInfo& game, JsonDocument& document) const {
  return system.store.load(storeName(game).c_str(), document) && document.size() > 0;
}

void GameRecords::saveSession(const GameInfo& game, const JsonDocument& document) {
  system.store.save(storeName(game).c_str(), document);
  sessions.insert(game.id);
}

void GameRecords::dropSession(const GameInfo& game) {
  if (sessions.erase(game.id) > 0) system.store.erase(storeName(game).c_str());
}

bool GameRecords::showsPerformance() const {
  Preferences preferences;
  if (!preferences.begin(listSpace, true)) return false;
  const bool shown = preferences.isKey("performance") && preferences.getUShort("performance") != 0;
  preferences.end();
  return shown;
}

void GameRecords::setShowsPerformance(bool shown) {
  Preferences preferences;
  if (!preferences.begin(listSpace, false)) return;
  preferences.putUShort("performance", shown ? 1 : 0);
  preferences.end();
}

}  // namespace cyborg
