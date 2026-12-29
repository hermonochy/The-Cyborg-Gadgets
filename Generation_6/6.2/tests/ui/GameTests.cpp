#include "../../src/games/framework/GameRecords.h"
#include "../unit/Check.h"
#include "Robot.h"

using namespace cyborg;

namespace {

void openGame(const char* id) {
  LaunchArguments arguments;
  arguments.text = id;
  robot::system().apps.open("games", arguments);
  robot::run(400);
}

bool isPaused() { return robot::sees("Resume"); }

}  // namespace

TEST(launchingGames) {
  robot::start();
  GameRecords::eraseAll();
  robot::open("games");
  robot::screenshot("games");
  CHECK(robot::tapText("Snake"));
  robot::screenshot("games-detail");
  CHECK(robot::sees("How to play"));
  robot::tapText("Play");
  const int before = host::state().framesShown;
  robot::run(1000);
  CHECK(host::state().framesShown - before > 20);  // Straight to the display.
  robot::screenshot("games-playing");
  // The two bars at the top, then every entry of the menu.
  robot::tap(205, 20);
  CHECK(isPaused());
  robot::screenshot("games-paused");
  const int paused = host::state().framesShown;
  robot::run(500);
  EQUAL(host::state().framesShown, paused);
  robot::tapText("Settings");
  CHECK(robot::sees("Arena"));
  robot::screenshot("games-settings");
  robot::tapText("Arena");
  robot::tapText("Blocks");
  robot::back();
  CHECK(isPaused());
  robot::tapText("Restart");
  CHECK(!isPaused());
  robot::run(300);
  robot::back();  // The side button pauses as well.
  CHECK(isPaused());
  robot::tapText("Exit");
  CHECK(robot::sees("How to play"));
  robot::back();
  CHECK(robot::sees("Recent"));
  robot::home();
}

TEST(gameOverAndScores) {
  robot::start();
  GameRecords::eraseAll();
  openGame("runner");
  robot::tapText("Play");
  CHECK(isLandscape(robot::system().orientation.current()));
  CHECK(robot::waitFor([] { return robot::sees("Play again"); }, 60000));  // Nobody jumps.
  robot::screenshot("games-over");
  CHECK(robot::sees("A new record!"));
  robot::tapText("Exit");
  CHECK(!isLandscape(robot::system().orientation.current()));
  CHECK(robot::sees("Your best"));
  robot::screenshot("games-scores");
  robot::home();
}

TEST(savedSessionsSurvive) {
  robot::start();
  GameRecords::eraseAll();
  openGame("breakout");
  robot::tapText("Play");
  robot::run(300);
  robot::tap(200, 300);
  robot::run(1500);
  robot::home();  // Leaves in the middle of the game.
  robot::waitFor([] { return !robot::system().fileJobs.isBusy(); });
  robot::open("games");
  CHECK(robot::sees("Go on with"));
  robot::tapText("Brickfall");
  robot::run(500);
  robot::screenshot("games-continued");
  CHECK(!robot::sees("could not be read"));
  robot::tap(205, 20);
  CHECK(robot::sees("Level 1"));
  robot::tapText("Exit");
  robot::home();
}

TEST(gamesAndTheRestOfTheSystem) {
  robot::start();
  System& system = robot::system();
  openGame("rocks");
  robot::tapText("Play");
  robot::run(500);
  // A notification appears over the running game without stopping it.
  system.notifications.post(icons::calendar, "Soldering club", "in 10 minutes", "calendar");
  robot::run(300);
  CHECK(system.shell.isAnythingOnTop());
  CHECK(!isPaused());
  robot::screenshot("games-notification");
  robot::run(5000);
  CHECK(!system.shell.isAnythingOnTop());
  // An alarm pauses it and can be answered.
  Alert alert;
  alert.title = "Wake up";
  alert.message = "07:30";
  system.notifications.raise(alert);
  robot::run(400);
  CHECK(robot::sees("Dismiss"));
  robot::screenshot("games-alarm");
  robot::tapText("Dismiss");
  CHECK(isPaused());
  robot::tapText("Resume");
  robot::run(300);
  // The screen goes dark: the game waits.
  system.power.turnScreenOff();
  robot::run(300);
  system.power.turnScreenOn();
  robot::run(300);
  CHECK(isPaused());
  EQUAL(static_cast<int>(system.audio.isActive(AudioChannel::Game)), 0);
  robot::tapText("Resume");
  // While someone plays, the screen stays on; after minutes without a touch, the game pauses itself.
  host::state().clockOffsetUs += int64_t{60} * 1000000;
  robot::run(200);
  CHECK(system.power.isScreenOn() && !isPaused());
  host::state().clockOffsetUs += int64_t{130} * 1000000;
  robot::run(200);
  CHECK(isPaused());
  robot::home();
  robot::screenshot("games-left");
  CHECK(!isPaused());
}

TEST(everyGameOpensAndCloses) {
  robot::start();
  const auto visitAll = [] {
    for (const GameInfo& game : GameRegistration::all()) {
      openGame(game.id);
      robot::tapText(robot::sees("New game") ? "Continue" : "Play");
      robot::run(250);
      robot::drag(100, 200, 260, 300, 200);
      CHECK(isLandscape(robot::system().orientation.current()) == game.view.isWide);
      robot::back();
      if (!isPaused()) printf("  %s\n", game.id);
      CHECK(isPaused() || robot::sees("Play again"));
      robot::tapText("Exit");
      robot::home();
    }
    robot::waitFor([] { return !robot::system().fileJobs.isBusy(); });
  };
  visitAll();
  visitAll();
  const size_t before = robot::interfaceMemory();
  visitAll();
  NEAR(robot::interfaceMemory(), before, 1200);
}

TEST(scoresAreKeptForEachTrack) {
  GameRecords records(System::instance());
  const GameInfo& race = *GameRegistration::find("circuit");
  for (int variant = 0; variant < 4; ++variant) records.clearScores(race, variant);
  EQUAL(records.addScore(race, 0, 90000), 1);
  EQUAL(records.addScore(race, 0, 80000), 1);  // Less is better.
  EQUAL(records.addScore(race, 0, 95000), 3);
  EQUAL(records.addScore(race, 2, 120000), 1);
  for (int run = 0; run < 6; ++run) records.addScore(race, 0, 70000 + run * 1000);
  EQUAL(records.scores(race, 0).size(), GameRecords::scoresPerGame);
  EQUAL(records.scores(race, 0).front().value, 70000);
  EQUAL(records.addScore(race, 0, 99000), 0);
  EQUAL(records.scores(race, 2).size(), size_t{1});
  records.clearScores(race, 0);
  CHECK(records.scores(race, 0).empty());
  EQUAL(records.scores(race, 2).front().value, 120000);
  records.clearScores(race, 2);
}
