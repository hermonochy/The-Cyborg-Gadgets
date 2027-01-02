#include <chrono>
#include <cstdlib>
#include <fstream>
#include <set>
#include <sstream>

#include "../../src/games/framework/GameSession.h"
#include "GamePictures.h"

using namespace cyborg;

// Every game is played for minutes by a clumsy player who touches, drags and tilts at random. Together with the address
// sanitizer, that finds what goes wrong only after a while.
TEST(everyGameSurvivesRandomPlay) {
  std::set<std::string> ids;
  const char* only = std::getenv("GAME");
  for (const GameInfo& info : GameRegistration::all()) {
    CHECK(ids.insert(info.id).second);
    CHECK(std::string(info.id).size() <= 10 && info.description && info.controls && info.create);
    if (only && std::string(only) != info.id) continue;
    for (uint32_t seed = 1; seed <= 3; ++seed) {
      GameBench bench(info, seed);
      // Each round uses other settings.
      for (const GameOption& option : info.options) bench.options[option.key] = static_cast<int>((seed + option.choices.size()) % option.choices.size());
      bench.session.start();
      int sessions = 0;
      for (int second = 0; second < 180; ++second) {
        bench.playAtRandom(1);
        if (second % 5 == 0) bench.draw();
        if (!bench.game().isOver()) continue;
        CHECK(!bench.game().verdict().empty());
        bench.draw();
        bench.session.start();
        ++sessions;
      }
      CHECK(bench.session.services().width > 0);
      if (seed == 1) printf("  %-10s %d sessions in three minutes, last score %d\n", info.id, sessions, bench.game().score());
    }
  }
}

TEST(savedGamesGoOnWhereTheyStopped) {
  for (const GameInfo& info : GameRegistration::all()) {
    if (!info.canSave) continue;
    GameBench bench(info, 5);
    bench.session.start();
    for (int second = 0; second < 40 && !bench.game().isOver(); ++second) bench.playAtRandom(1);
    if (bench.game().isOver()) {
      bench.session.start();
      bench.run(2);
    }
    JsonDocument saved;
    bench.session.save(saved.to<JsonObject>());
    CHECK(saved.size() > 0);
    CHECK(measureJson(saved) < 60000);
    GameBench other(info, 99);
    other.session.start();
    CHECK(other.session.load(saved.as<JsonObjectConst>()));
    // Some take the level up again from its beginning, with the score of that time.
    EQUAL(other.game().score(), saved["score"].is<int>() ? saved["score"].as<int>() : bench.game().score());
    JsonDocument again;
    other.session.save(again.to<JsonObject>());
    if (measureJson(again) != measureJson(saved)) printf("  %s: %zu and %zu bytes\n", info.id, measureJson(saved), measureJson(again));
    NEAR(measureJson(again), measureJson(saved), 200);
    for (int second = 0; second < 20 && !other.game().isOver(); ++second) other.playAtRandom(1);
    other.draw();
    // Nonsense must be refused or ignored, never crash.
    JsonDocument broken;
    CHECK(deserializeJson(broken, R"({"level":-7,"lives":999,"score":"many","bricks":"x","map":[1,2],"player":{"x":1e9,"y":-1e9},"seed":-1})") == DeserializationError::Ok);
    other.session.start();
    if (!other.session.load(broken.as<JsonObjectConst>())) other.session.start();
    other.run(3);
    other.draw();
  }
}

TEST(brokenLevelFilesAreHarmless) {
  GameRandom dice(5);
  std::vector<std::string> contents = {"---", "---\n---\n", "\n\n\n", "S", "S\r\nE\r\n", "Name;60;g", "Name;60;g\n1,1 2,2", "Name;60;g\n100,100 100,100 100,100 100,100\n", "Name;9999;q\n0,0 1e30,5 nan,3 4,-1e30\n", std::string(3000, '#'),
                                       "Name\nS#########E\n---", std::string(200, '\n') + "S.E"};
  for (int number = 0; number < 12; ++number) {
    std::string noise;
    for (int letter = 0; letter < 900; ++letter) noise += dice.chance(0.09f) ? '\n' : "S#E.~ODkc1HX;, 09-LMwhfgdb\r"[dice.below(28)];
    contents.push_back(noise);
  }
  for (const GameInfo& info : GameRegistration::all()) {
    if (const char* only = std::getenv("GAME"); only && std::string(only) != info.id) continue;
    for (const std::string& content : contents) {
      GameBench bench(info, 3);
      bench.ownContent = content;
      bench.session.start();
      bench.playAtRandom(3);
      bench.draw();
    }
  }
}

TEST(simulationDoesNotDependOnTheFrameRate) {
  for (const GameInfo& info : GameRegistration::all()) {
    GameBench smooth(info, 3), rough(info, 3);
    smooth.session.start();
    rough.session.start();
    int smoothSteps = 0, roughSteps = 0;
    for (int frame = 0; frame < 180; ++frame) smoothSteps += smooth.session.advance(1 / 60.0f);
    for (int frame = 0; frame < 45; ++frame) roughSteps += rough.session.advance(4 / 60.0f);
    NEAR(smoothSteps, roughSteps, 3);
    if (!smooth.game().isOver()) NEAR(smooth.game().score(), rough.game().score(), std::max(3.0, smooth.game().score() * 0.05));
  }
}

// Writes a picture of every game after a few seconds of play into the folder in GAME_PICTURES.
TEST(gamePictures) {
  if (!std::getenv("GAME_PICTURES")) return;
  const char* only = std::getenv("GAME");
  const int seconds = std::getenv("SECONDS_IN") ? std::atoi(std::getenv("SECONDS_IN")) : 6;
  for (const GameInfo& info : GameRegistration::all()) {
    if (only && std::string(only) != info.id) continue;
    GameBench bench(info, 11);
    bench.session.start();
    for (int second = 0; second < seconds; ++second) {
      bench.playAtRandom(1);
      if (bench.game().isOver()) bench.session.start();
    }
    savePicture(bench, info.id);
  }
}

// Compares what the games ask of the processor. The numbers are those of this PC; only their relation says something
// about the watch.
TEST(gameCosts) {
  if (!std::getenv("GAME_COSTS")) return;
  using Clock = std::chrono::steady_clock;
  for (const GameInfo& info : GameRegistration::all()) {
    GameBench bench(info, 3);
    bench.session.start();
    double steps = 0, pictures = 0, worst = 0;
    int stepCount = 0, pictureCount = 0;
    std::vector<uint16_t> pixels(bench.pixels.size());
    for (int second = 0; second < 90; ++second) {
      const auto begun = Clock::now();
      bench.playAtRandom(1);
      steps += std::chrono::duration<double, std::micro>(Clock::now() - begun).count();
      stepCount += info.view.stepsPerSecond;
      for (int picture = 0; picture < 4; ++picture) {
        Painter painter(pixels.data(), bench.session.width(), bench.session.height());
        const auto started = Clock::now();
        bench.session.draw(painter);
        const double spent = std::chrono::duration<double, std::micro>(Clock::now() - started).count();
        pictures += spent;
        worst = std::max(worst, spent);
        ++pictureCount;
      }
      if (bench.game().isOver()) bench.session.start();
    }
    printf("  %-10s %d x %d  step %6.1f us, picture %6.0f us, at most %6.0f us\n", info.id, bench.session.width(), bench.session.height(), steps / stepCount, pictures / pictureCount, worst);
  }
}

// Prints the list of games for docs/GAMES.md, so that it cannot differ from what the watch shows.
TEST(gameList) {
  if (!std::getenv("GAME_LIST")) return;
  int category = -1;
  for (const GameInfo& info : GameRegistration::all()) {
    if (static_cast<int>(info.category) != category) printf("\n## %s\n", nameOf(info.category));
    category = static_cast<int>(info.category);
    printf("\n### %s\n\n%s\n\n**Controls.** %s\n\n", info.name, info.description, info.controls);
    std::string line;
    for (const GameOption& option : info.options) {
      line += std::string(line.empty() ? "" : "; ") + option.name + " (";
      for (size_t choice = 0; choice < option.choices.size(); ++choice) line += std::string(choice ? ", " : "") + option.choices[choice];
      line += ")";
    }
    if (!line.empty()) printf("**Settings.** %s.%s%s\n", line.c_str(), info.usesTilt ? " Tilt sensitivity, dead zone and inversion." : "", info.canSave ? " The game in progress is saved." : "");
    if (line.empty() && info.canSave) printf("The game in progress is saved.\n");
  }
}

// The files in data/ are meant as a starting point for the player's own levels, so they must work from the card, too.
TEST(levelFilesWork) {
  const std::pair<const char*, const char*> files[] = {{"breakout", "levels.txt"}, {"climber", "levels.txt"}, {"arena", "maps.txt"}, {"station", "maps.txt"}, {"circuit", "tracks.txt"}, {"gate", "maps.txt"}, {"marble", "levels.txt"}};
  for (const auto& [id, file] : files) {
    std::ifstream stream(std::string(TEST_DATA) + "/../../data/files/Games/" + id + "/" + file);
    std::stringstream content;
    content << stream.rdbuf();
    CHECK(content.str().size() > 200);
    GameBench own(*GameRegistration::find(id), 3), usual(*GameRegistration::find(id), 3);
    own.ownContent = content.str();
    own.session.start();
    usual.session.start();
    own.playAtRandom(5);
    usual.playAtRandom(5);
    own.draw();
    usual.draw();
    CHECK(own.pixels == usual.pixels);  // The same levels as those in the firmware.
  }
}
