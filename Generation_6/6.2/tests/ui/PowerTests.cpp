#include "../../src/config/Icons.h"
#include "../../src/hardware/SleepControl.h"
#include "../unit/Check.h"
#include "Robot.h"

using namespace cyborg;

TEST(screenTimeoutAndWaking) {
  robot::start();
  System& system = robot::system();
  robot::open("maths");
  robot::run(17000);
  CHECK(system.power.isScreenOn());
  CHECK(host::state().brightness < 60);  // Dimmed as a warning.
  robot::run(4000);
  CHECK(!system.power.isScreenOn());
  CHECK(host::state().displayAsleep);
  // The touch that wakes the screen must not press anything.
  robot::tap(200, 160);
  CHECK(system.power.isScreenOn());
  CHECK(robot::sees("Calculator") && robot::sees("Graphs"));
  robot::tapText("Units");
  CHECK(robot::sees("Length"));
  robot::home();
}

TEST(alarmWakesTheScreen) {
  robot::start();
  System& system = robot::system();
  const CivilTime soon = system.time.localAt(system.time.nowUtc() + 90);
  Alarm alarm;
  alarm.hour = static_cast<uint8_t>(soon.hour);
  alarm.minute = static_cast<uint8_t>(soon.minute);
  alarm.label = "Tea";
  const uint32_t id = system.alarms.save(alarm);
  system.power.turnScreenOff();
  CHECK(robot::waitFor([&] { return system.notifications.currentAlert() != nullptr; }, 120000));
  robot::run(400);
  CHECK(system.power.isScreenOn());
  CHECK(robot::sees("Tea"));
  CHECK(system.audio.isActive(AudioChannel::Alert));
  const int64_t snoozedAt = system.time.nowUtc();
  robot::tapText("Snooze 9 min");
  CHECK(!system.notifications.currentAlert());
  NEAR(system.alarms.nextRing() - snoozedAt, 540, 3);
  system.alarms.remove(id);
  robot::home();
}

TEST(timerRingsWhileAnotherApplicationIsOpen) {
  robot::start();
  System& system = robot::system();
  system.timer.start(5);
  robot::open("score");
  CHECK(robot::waitFor([&] { return system.notifications.currentAlert() != nullptr; }, 8000));
  robot::run(300);
  robot::screenshot("alert-timer");
  robot::tapText("Dismiss");
  EQUAL(std::string(system.apps.currentId()), "score");
  EQUAL(static_cast<int>(system.timer.state()), static_cast<int>(RunState::Idle));
  robot::home();
}

TEST(sideButtons) {
  robot::start();
  System& system = robot::system();
  const auto press = [&system] {
    system.power.noteActivity();  // As the button driver does.
    system.pressButton(ButtonId::Boot, ButtonGesture::ShortPress);
    robot::run(400);
  };
  // Every button action must be safe from every place.
  for (int action = 0; action < buttonActionCount; ++action) {
    if (static_cast<ButtonAction>(action) == ButtonAction::ToggleScreen) continue;
    for (const char* app : {"", "calendar", "settings"}) {
      robot::home();
      if (*app) robot::open(app);
      system.settings.change([action](SystemSettings& s) { s.bootShort = static_cast<ButtonAction>(action); });
      press();
      press();
    }
  }
  system.stopwatch.pause();
  system.stopwatch.reset();
  system.settings.change([](SystemSettings& s) { s.bootShort = ButtonAction::Back; });
  robot::home();
  robot::open("maths");
  robot::tapText("Units");
  press();
  CHECK(robot::sees("Calculator"));
  press();
  CHECK(system.apps.isHome());
}

TEST(sessionSurvivesDeepSleep) {
  robot::start();
  System& system = robot::system();
  robot::open("files");
  robot::tapText("Internal");
  robot::run(300);
  system.apps.saveSession();
  robot::home();
  system.apps.forgetStates();
  system.apps.restoreSession();
  robot::run(500);
  EQUAL(std::string(system.apps.currentId()), "files");
  CHECK(robot::sees("/flash/files"));
  robot::home();
}

TEST(factoryResetKeepsTheCard) {
  robot::start();
  robot::open("settings");
  robot::tapText("Restart and reset");
  robot::tapText("Factory reset");
  robot::screenshot("reset-1");
  robot::tapText("Continue");
  robot::screenshot("reset-2");
  CHECK(robot::sees("Keep its files"));
  robot::back();  // Backing out at any point changes nothing.
  CHECK(robot::sees("Factory reset"));
  robot::home();
}
