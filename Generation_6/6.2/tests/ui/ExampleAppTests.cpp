// Compiles and runs the example from docs/ADDING_AN_APP.md exactly as it is printed there.
#include "../../docs/WaterApp.cpp"

#include "../unit/Check.h"
#include "Robot.h"

TEST(exampleApplication) {
  robot::start();
  robot::system().shell.openLauncher();
  robot::run(400);
  CHECK(robot::tapText("Water"));
  for (int glass = 0; glass < 8; ++glass) robot::tapText("Drink one");
  CHECK(robot::sees("8"));
  robot::run(400);
  CHECK(robot::sees("Goal reached"));
  robot::screenshot("example");
  robot::home();
  robot::run(6000);
  robot::open("water");
  CHECK(robot::sees("8"));  // Remembered.
  robot::tapText(cyborg::icons::trash);
  robot::tapText("Reset");
  CHECK(robot::sees("0"));
  robot::home();
}
