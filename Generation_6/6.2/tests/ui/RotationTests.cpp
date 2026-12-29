#include "../../src/AppKit.h"
#include "../unit/Check.h"
#include "Robot.h"

using namespace cyborg;

namespace {

int shown() { return static_cast<int>(robot::system().orientation.current()); }

}  // namespace

TEST(screenTurnsWithTheWatch) {
  robot::start();
  robot::open("settings");
  const size_t before = robot::interfaceMemory();
  for (const ScreenOrientation orientation : {ScreenOrientation::LeftEdgeUp, ScreenOrientation::UpsideDown, ScreenOrientation::RightEdgeUp, ScreenOrientation::Portrait}) {
    robot::turn(orientation);
    EQUAL(shown(), static_cast<int>(orientation));
    EQUAL(layout::width, isLandscape(orientation) ? 502 : 410);
    robot::screenshot("turned-" + std::to_string(static_cast<int>(orientation)));
    // Touches land where the picture is.
    CHECK(robot::tapText("Date and time"));
    CHECK(robot::sees("Set automatically"));
    robot::tap(30, 70);  // The back button.
    CHECK(robot::sees("Restart and reset"));
    robot::drag(layout::width / 2, 300, layout::width / 2, 120);
    robot::drag(layout::width / 2, 150, layout::width / 2, 380);
  }
  NEAR(robot::interfaceMemory(), before, 1500);
}

TEST(orientationCanBeLocked) {
  robot::start();
  OrientationService& orientation = robot::system().orientation;
  orientation.chooseMode(RotationMode::Portrait);
  robot::run(100);
  robot::turn(ScreenOrientation::LeftEdgeUp);
  EQUAL(shown(), 0);
  orientation.chooseMode(RotationMode::Automatic);
  robot::turn(ScreenOrientation::LeftEdgeUp);
  EQUAL(shown(), 1);
  orientation.chooseMode(RotationMode::Locked);
  robot::run(100);
  robot::turn(ScreenOrientation::Portrait);
  EQUAL(shown(), 1);
  orientation.chooseMode(RotationMode::Landscape);
  robot::turn(ScreenOrientation::RightEdgeUp);
  EQUAL(shown(), 3);
  robot::turn(ScreenOrientation::Portrait);
  EQUAL(shown(), 3);
  orientation.chooseMode(RotationMode::Automatic);
  robot::turn(ScreenOrientation::Portrait);
  EQUAL(shown(), 0);
}

TEST(unsavedTextSurvivesTurning) {
  robot::start();
  robot::open("notepad");
  robot::tapText("New note");
  robot::typeText("Turning ");
  robot::turn(ScreenOrientation::LeftEdgeUp);
  robot::typeText("keeps it");
  robot::screenshot("turned-editor");
  robot::turn(ScreenOrientation::Portrait);
  robot::typeText(" all");
  robot::screenshot("turned-editor-back");
  robot::back();
  robot::back();
  CHECK(robot::sees("Save") || robot::sees("Discard"));
  robot::home();
}

// Pictures of every application lying on its side, to look at.
TEST(everythingInLandscape) {
  if (!std::getenv("CYBORG_SCREENSHOTS")) return;
  robot::start();
  robot::turn(ScreenOrientation::LeftEdgeUp);
  for (int face = 0; face < 3; ++face) {
    robot::system().settings.change([face](SystemSettings& s) { s.watchFace = static_cast<uint8_t>(face); });
    robot::run(300);
    robot::screenshot("wide-face" + std::to_string(face));
  }
  robot::system().shell.openLauncher();
  robot::run(300);
  robot::screenshot("wide-launcher");
  robot::system().shell.closeLauncher();
  robot::system().shell.toggleQuickPanel();
  robot::run(300);
  robot::screenshot("wide-panel");
  robot::system().shell.toggleQuickPanel();
  for (const char* id : {"time", "calendar", "maths", "random", "score", "metronome", "files", "notepad", "images", "music", "video", "wifi", "settings", "sleep"}) {
    robot::open(id);
    robot::run(300);
    robot::screenshot(std::string("wide-") + id);
  }
  const auto visit = [](const char* app, std::initializer_list<const char*> taps, const char* name) {
    robot::open(app);
    for (const char* text : taps) robot::tapText(text);
    robot::run(300);
    robot::screenshot(std::string("wide-") + name);
    ui::dialogs::closeAll();
  };
  visit("time", {"Timer"}, "timer");
  visit("time", {"Stopwatch"}, "stopwatch");
  visit("time", {"Alarms"}, "alarms");
  visit("maths", {"Calculator"}, "calculator");
  visit("maths", {"Graph"}, "graph");
  visit("maths", {"Units"}, "units");
  visit("maths", {"base"}, "bases");
  visit("settings", {"Display"}, "display");
  visit("settings", {"Display", "Orientation"}, "pick");
  visit("settings", {"Date and time"}, "datetime");
  ui::dialogs::enterTime("Alarm time", 7, 30, true, [](int, int) {});
  robot::run(300);
  robot::screenshot("wide-entertime");
  ui::dialogs::closeAll();
  ui::dialogs::enterDuration("Timer", 90, [](uint32_t) {});
  robot::run(300);
  robot::screenshot("wide-duration");
  ui::dialogs::closeAll();
  ui::dialogs::enterNumber("Highest number", {}, [](double) {});
  robot::run(300);
  robot::screenshot("wide-number");
  ui::dialogs::closeAll();
  ui::dialogs::enterText("Network password", {}, [](const std::string&) {});
  robot::run(300);
  robot::screenshot("wide-text");
  ui::dialogs::closeAll();
  ui::dialogs::choose("Holiday.jpg", {{icons::info, "Details", [] {}}, {icons::copy, "Copy", [] {}}, {icons::cut, "Move", [] {}}, {icons::edit, "Rename", [] {}}, {icons::trash, "Delete", [] {}, true}});
  robot::run(300);
  robot::screenshot("wide-choose");
  ui::dialogs::closeAll();
  ui::dialogs::confirm("Delete folder?", "Projects and everything in it will be removed. This cannot be undone.", "Delete", true, [] {});
  robot::run(300);
  robot::screenshot("wide-confirm");
  ui::dialogs::closeAll();
  robot::turn(ScreenOrientation::Portrait);
  robot::home();
}
