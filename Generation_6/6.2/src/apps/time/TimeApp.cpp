#include "../../AppKit.h"
#include "TimePages.h"

namespace cyborg {

namespace {

constexpr const char* defaultZones[] = {"America/New_York", "Asia/Tokyo"};

class TimeMenuPage : public Page {
 public:
  explicit TimeMenuPage(std::vector<std::string>& selectedZones) : zones(selectedZones) {}
  std::string title() const override { return "Time"; }

  void build() override {
    lv_obj_t* list = ui::scrollColumn(content());
    clock = ui::listRow(list, icons::clock, "Clock", " ", [this] { app().show<ClockPage>(); });
    alarm = ui::listRow(list, icons::alarm, "Alarms", " ", [this] { app().show<AlarmsPage>(); });
    timer = ui::listRow(list, icons::hourglass, "Timer", " ", [this] { app().show<TimerPage>(); });
    stopwatch = ui::listRow(list, icons::stopwatch, "Stopwatch", " ", [this] { app().show<StopwatchPage>(); });
    ui::listRow(list, icons::world, "World clock", std::to_string(zones.size()) + " places", [this] { app().show<WorldClockPage>(zones); });
    every(500, [this] { update(); });
  }

  void onShow() override { update(); }

 private:
  void update() {
    System& os = system();
    ui::setDetail(clock, os.time.formatTime(os.time.now(), true));
    const int64_t next = os.alarms.nextRing();
    ui::setDetail(alarm, next == noDeadline ? "None set" : "Next " + os.time.formatTime(os.time.localAt(next)));
    ui::setDetail(timer, os.timer.state() == RunState::Idle ? "Ready" : formatDuration(os.timer.remainingMs()));
    ui::setDetail(stopwatch, os.stopwatch.state() == RunState::Idle ? "Ready" : formatDuration(os.stopwatch.elapsedMs()));
  }

  std::vector<std::string>& zones;
  ui::ListRow clock, alarm, timer, stopwatch;
};

class TimeApp : public App {
 public:
  void onOpen(const LaunchArguments&) override { show<TimeMenuPage>(zones); }

  void saveState(JsonObject state) const override {
    const JsonArray list = state["zones"].to<JsonArray>();
    for (const std::string& zone : zones) list.add(zone);
  }

  void restoreState(JsonObjectConst state) override {
    zones.clear();
    for (const JsonVariantConst zone : state["zones"].as<JsonArrayConst>()) {
      if (findZone(zone | "")) zones.push_back(zone.as<std::string>());
    }
  }

  void onClose() override {
    // World clock choices outlast restarts, unlike the rest of the session.
    JsonDocument document(LargeJsonAllocator::instance());
    saveState(document.to<JsonObject>());
    system().store.save("worldclock", document);
  }

  TimeApp() {
    JsonDocument document(LargeJsonAllocator::instance());
    if (system().store.load("worldclock", document)) {
      restoreState(document.as<JsonObjectConst>());
    } else {
      zones.assign(std::begin(defaultZones), std::end(defaultZones));
    }
  }

 private:
  std::vector<std::string> zones;
};

const AppRegistration registration({"time", "Time", icons::clock, 10, [] { return std::make_unique<TimeApp>(); }});

}  // namespace

}  // namespace cyborg
