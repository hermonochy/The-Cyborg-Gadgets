#include "../../src/config/Icons.h"
#include "../../src/ui/Launcher.h"
#include "../unit/Check.h"
#include "Robot.h"

using namespace cyborg;

TEST(startsOnTheWatchFace) {
  host::state().battery = {.present = true, .percent = 78};
  robot::start();
  robot::run(1500);
  CHECK(robot::system().apps.isHome());
  robot::screenshot("face-pulse");
}

TEST(launcherCanBeArranged) {
  robot::start();
  robot::system().store.erase("launcher");
  const auto placeOf = [](const char* name) {
    lv_area_t area;
    lv_obj_get_coords(lv_obj_get_parent(robot::findText(name)), &area);
    return lv_point_t{(area.x1 + area.x2) / 2, (area.y1 + area.y2) / 2};
  };
  const auto indexOf = [](const char* name) { return lv_obj_get_index(lv_obj_get_parent(robot::findText(name))); };
  robot::system().shell.openLauncher();
  robot::run(400);
  CHECK(robot::sees("Hold an icon to move it"));
  const int before = indexOf("Time");
  const lv_point_t from = placeOf("Time"), to = {from.x, from.y + 130};
  robot::carry(from.x, from.y, to.x, to.y);
  CHECK(robot::system().apps.isHome());  // Letting go does not start it.
  EQUAL(indexOf("Time"), before + 3);
  robot::screenshot("launcher-arranged");
  robot::system().shell.closeLauncher();
  robot::run(300);
  robot::system().shell.openLauncher();
  robot::run(300);
  CHECK(!robot::sees("Hold an icon to move it"));
  EQUAL(indexOf("Time"), before + 3);
  // Without dragging, a choice of places appears.
  robot::hold(placeOf("Time").x, placeOf("Time").y);
  robot::screenshot("launcher-places");
  robot::tapText("To the beginning");
  EQUAL(indexOf("Time"), 0);
  // Near the edge the launcher scrolls along.
  robot::carry(placeOf("Time").x, placeOf("Time").y, 200, 480);
  CHECK(indexOf("Time") > 9);
  robot::hold(placeOf("Time").x, placeOf("Time").y);
  robot::tapText("Original order of all");
  EQUAL(indexOf("Time"), before);
  robot::home();
}

TEST(launcherOrder) {
  using Names = std::vector<std::string>;
  CHECK((arranged({"a", "b", "c"}, {}) == Names{"a", "b", "c"}));
  CHECK((arranged({"a", "b", "c", "d"}, {"d", "a", "c", "gone", "a"}) == Names{"d", "a", "b", "c"}));
  CHECK((arranged({"new", "a", "b"}, {"b", "a"}) == Names{"new", "b", "a"}));
}

TEST(launcherAndPanels) {
  robot::start();
  robot::drag(200, 400, 200, 150);
  lv_area_t area;
  lv_obj_get_coords(robot::findText("Time"), &area);
  CHECK(area.y1 > 0 && area.y1 < 250);  // The swipe opens the launcher but does not scroll it.
  robot::screenshot("launcher");
  robot::tapText("Time");
  CHECK(!robot::system().apps.isHome());
  robot::screenshot("time-menu");
  robot::tapText("Clock");
  robot::screenshot("time-clock");
  robot::tapText("Analogue");
  robot::screenshot("time-clock-analogue");
  robot::tapText("Set time");
  robot::screenshot("dialog-time");
  robot::back();
  robot::tapText("Set date");
  robot::screenshot("dialog-date");
  robot::back();
  robot::back();
  robot::tapText("Alarms");
  robot::screenshot("alarms-empty");
  Alarm alarm;
  alarm.hour = 7;
  alarm.minute = 15;
  alarm.weekdays = 0b0111110;
  alarm.label = "Work";
  robot::system().alarms.save(alarm);
  alarm.hour = 9;
  alarm.weekdays = 0;
  alarm.enabled = false;
  alarm.label = "";
  robot::system().alarms.save(alarm);
  robot::run(300);
  robot::screenshot("alarms");
  robot::tapText("07:15");
  robot::screenshot("alarm-edit");
  robot::tapText("Label");
  robot::screenshot("dialog-text");
  robot::back();
  robot::back();
  robot::back();
  robot::tapText("Timer");
  robot::screenshot("timer");
  robot::tapText("5");
  robot::run(3000);
  robot::screenshot("timer-running");
  robot::back();
  robot::tapText("Stopwatch");
  robot::system().stopwatch.start();
  robot::run(1200);
  robot::system().stopwatch.lap();
  robot::run(900);
  robot::system().stopwatch.lap();
  robot::run(300);
  robot::screenshot("stopwatch");
  robot::system().stopwatch.pause();
  robot::back();
  robot::tapText("World clock");
  robot::screenshot("worldclock");
  robot::drag(200, 10, 200, 200);
  robot::run(300);
  robot::screenshot("quickpanel");
  robot::back();
  robot::system().shell.toggleRecents();
  robot::run(400);
  robot::screenshot("recents");
  robot::back();
  robot::system().timer.reset();
  robot::home();
}

TEST(everyWatchFace) {
  robot::start();
  robot::hold(200, 250);
  robot::screenshot("dialog-pick");
  robot::tapText("Orbit");
  robot::run(1500);
  robot::screenshot("face-orbit");
  robot::system().settings.change([](SystemSettings& s) { s.watchFace = 2; });
  robot::run(1500);
  robot::screenshot("face-reactor");
  robot::system().settings.change([](SystemSettings& s) { s.watchFace = 0; });
}

TEST(alertsAndMessages) {
  robot::start();
  Alert alert;
  alert.kind = AlertKind::Alarm;
  alert.title = "Work";
  alert.message = "07:15";
  alert.canSnooze = true;
  robot::system().notifications.raise(alert);
  robot::run(500);
  robot::screenshot("alert-alarm");
  robot::tapText("Dismiss");
  CHECK(!robot::system().notifications.currentAlert());
  robot::system().notifications.post(icons::calendar, "Dentist", "in 10 minutes", "time");
  robot::run(500);
  robot::screenshot("notification-toast");
  robot::run(5000);
}

TEST(mathsTools) {
  robot::start();
  robot::open("maths");
  robot::screenshot("maths-menu");
  robot::tapText("Calculator");
  for (const char* key : {"1", "÷", "3", "+", "1", "÷", "4", "="}) robot::pressKeypad(key);
  CHECK(robot::sees("7/12"));
  robot::screenshot("calculator");
  robot::pressKeypad("f(x)");
  robot::screenshot("calculator-functions");
  robot::pressKeypad("sin");
  for (const char* key : {"3", "0", ")", "="}) robot::pressKeypad(key);
  CHECK(robot::sees("0.5"));
  for (const char* key : {"+", "1", "="}) robot::pressKeypad(key);
  CHECK(robot::sees("Ans+1"));
  CHECK(robot::sees("1.5"));
  for (const char* key : {"1", "÷", "0", "="}) robot::pressKeypad(key);
  CHECK(robot::sees("Cannot divide by zero"));
  robot::screenshot("calculator-error");
  robot::tapText(icons::history);
  robot::screenshot("calculator-history");
  robot::back();
  robot::back();

  robot::tapText("Graphs");
  robot::waitFor([] { return !robot::system().workJobs.isBusy(); });
  robot::run(300);
  robot::screenshot("graph");
  robot::tapText(icons::crosshair);
  robot::drag(200, 250, 280, 250);
  robot::screenshot("graph-trace");
  robot::tapText(icons::crosshair);
  robot::drag(200, 250, 260, 330);
  robot::waitFor([] { return !robot::system().workJobs.isBusy(); });
  robot::run(200);
  robot::tapText(icons::minus);
  robot::waitFor([] { return !robot::system().workJobs.isBusy(); });
  robot::run(200);
  robot::screenshot("graph-moved");
  robot::tapText(icons::equation);
  robot::screenshot("graph-functions");
  robot::tapText(icons::plus);
  robot::pressKeypad("f(x)");
  robot::pressKeypad("tan");
  robot::pressKeypad("x");
  robot::pressKeypad(")");
  robot::screenshot("graph-entry");
  robot::tapText(icons::check);
  CHECK(robot::sees("tan(x)"));
  robot::back();
  robot::waitFor([] { return !robot::system().workJobs.isBusy(); });
  robot::run(300);
  robot::screenshot("graph-tan");
  robot::back();

  robot::tapText("Equations");
  robot::waitFor([] { return robot::sees("x₁ = 2"); });
  robot::screenshot("equation");
  robot::tapText("Two unknowns");
  robot::screenshot("equation-pair");
  robot::back();
  robot::tapText("Inequalities");
  robot::screenshot("inequality");
  robot::tapText("Tap to change");
  robot::screenshot("inequality-entry");
  robot::back();
  robot::back();
  robot::tapText("Number bases");
  CHECK(robot::sees("FF"));
  robot::screenshot("bases");
  robot::tapText(icons::swap);
  robot::screenshot("bases-hex");
  robot::back();
  robot::tapText("Units");
  robot::screenshot("units");
  robot::home();
}

TEST(gamesAndMusicTools) {
  robot::start();
  robot::open("random");
  robot::tapText("Generate");
  robot::screenshot("random");
  robot::open("score");
  robot::tapText(icons::plus);
  robot::tapText(icons::plus);
  robot::tapText(icons::undo);
  CHECK(robot::sees("1"));
  robot::screenshot("score");
  robot::open("metronome");
  robot::tapText(icons::play);
  robot::run(700);
  robot::screenshot("metronome");
  CHECK(robot::system().metronome.isRunning());
  robot::system().metronome.stop();
  robot::home();
}

TEST(calendar) {
  robot::start();
  const CivilTime now = robot::system().time.now();
  CalendarEvent event;
  event.title = "Robotics club";
  event.year = now.year;
  event.month = now.month;
  event.day = std::min(now.day + 1, daysInMonth(now.year, now.month));
  event.startMinute = 17 * 60 + 30;
  event.endMinute = 19 * 60;
  event.reminderMinutes = 30;
  robot::system().calendar.save(event);
  robot::open("calendar");
  robot::screenshot("calendar");
  const int firstColumn = (weekdayOf(now.year, now.month, 1) + 6) % 7, cell = firstColumn + event.day - 1;
  robot::tap(10 + 390 * (cell % 7) / 7 + 28, 98 + 28 + cell / 7 * 48 + 20);
  CHECK(robot::sees("17:30 to 19:00"));
  robot::screenshot("calendar-day");
  robot::tapText("Robotics club");
  robot::screenshot("calendar-event");
  robot::home();
}

TEST(connections) {
  robot::start();
  host::state().networks = {{"Workshop", -48, WifiSecurity::Wpa2, 6}, {"Library", -70, WifiSecurity::Open, 1}, {"Garage", -80, WifiSecurity::Wpa3, 11}};
  host::state().wifiPassword = "Tr1cky#Pass";
  robot::open("wifi");
  robot::tapText("Wi-Fi", 1);
  robot::waitFor([] { return robot::sees("Workshop"); });
  robot::run(300);
  robot::screenshot("wifi");
  robot::tapText("Workshop");
  robot::typeText("Tr1cky#Pass");
  robot::screenshot("wifi-password");
  robot::tapText(icons::check);
  robot::waitFor([] { return robot::system().wifi.isConnected(); });
  robot::run(300);
  CHECK(robot::system().wifi.isConnected());
  robot::screenshot("wifi-connected");
  robot::tapText("Status");
  robot::screenshot("wifi-info");
  robot::system().wifi.setEnabled(false);
  robot::home();
}

TEST(settingsAndSleep) {
  robot::start();
  robot::open("settings");
  robot::screenshot("settings");
  const std::pair<const char*, const char*> pages[] = {{"Display", "display"}, {"Sound", "sound"}, {"Date and time", "time"}, {"Connections", "connections"},
                                                       {"Motion", "motion"}, {"Power", "power"}, {"Buttons", "buttons"}, {"Storage", "storage"}, {"About", "about"},
                                                       {"Restart and reset", "reset"}};
  for (const auto& [title, name] : pages) {
    robot::tapText(title);
    robot::waitFor([] { return !robot::system().fileJobs.isBusy(); });
    robot::run(300);
    robot::screenshot(std::string("settings-") + name);
    robot::back();
  }
  robot::tapText("About");
  robot::tapText("Running tasks");
  robot::screenshot("settings-tasks");
  robot::open("sleep");
  robot::run(1100);
  robot::screenshot("sleep");
  robot::home();
}
