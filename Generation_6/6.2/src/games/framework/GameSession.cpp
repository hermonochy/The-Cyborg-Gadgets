#include "GameSession.h"

#include "../../config/Board.h"
#include "../../services/BuiltInFiles.h"

namespace cyborg {

namespace {

constexpr int mostStepsAtOnce = 6;  // After a hiccup, time is dropped rather than made up in a rush.
constexpr float swipePixels = 30;   // On the screen, about 2.4 mm.

}  // namespace

GameSession::GameSession(const GameInfo& chosen, GameAudio& audio, Setup setup) : info(chosen), seed(setup.seed) {
  provided.width = (info.view.isWide ? board::screenHeight : board::screenWidth) / info.view.scale;
  provided.height = (info.view.isWide ? board::screenWidth : board::screenHeight) / info.view.scale;
  provided.audio = &audio;
  provided.option = std::move(setup.option);
  provided.readAsset = [id = info.id, read = std::move(setup.readAsset)](const char* fileName, AssetPlace place) {
    if (place != AssetPlace::Firmware) return read ? read(fileName, place) : std::string();
    const BuiltInFile* file = findBuiltInFile(std::string("Games/") + id + "/" + fileName);
    return file ? std::string(reinterpret_cast<const char*>(file->content), file->size) : std::string();
  };
}

void GameSession::start() {
  provided.random.seed(seed);
  seed = provided.random.next();
  tracker.reset();
  waiting = 0;
  game = info.create();
  game->services = &provided;
  provided.touch = {};
  game->start();
}

void GameSession::step() {
  const float dt = stepSeconds();
  provided.touch = tracker.next(dt, swipePixels / static_cast<float>(info.view.scale));
  provided.tilt.update(dt);
  game->update(dt);
}

int GameSession::advance(float seconds) {
  waiting = std::min(waiting + seconds, stepSeconds() * mostStepsAtOnce);
  int steps = 0;
  while (waiting >= stepSeconds() && !game->isOver()) {
    waiting -= stepSeconds();
    step();
    ++steps;
  }
  return steps;
}

}  // namespace cyborg
