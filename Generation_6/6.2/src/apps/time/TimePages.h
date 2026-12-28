#pragma once

#include <memory>
#include <vector>

#include "../../core/App.h"
#include "../../services/AlarmService.h"
#include "../../ui/WatchFace.h"
#include "../../ui/Widgets.h"

namespace cyborg {

class ClockPage : public Page {
 public:
  std::string title() const override { return "Clock"; }
  void build() override;
  void onShow() override { update(); }
  void onEvent(const Event& event) override;

 private:
  void update();
  void showSync();

  std::unique_ptr<AnalogueDial> dial;
  lv_obj_t* digital = nullptr;
  lv_obj_t* date = nullptr;
  lv_obj_t* zone = nullptr;
  ui::ListRow sync;
  bool isAnalogue = false;
};

class WorldClockPage : public Page {
 public:
  explicit WorldClockPage(std::vector<std::string>& selectedZones) : zones(selectedZones) {}
  std::string title() const override { return "World clock"; }
  void build() override;
  void onShow() override { update(); }

 private:
  void rebuild();
  void update();
  void addCity();

  struct Entry {
    TimeZone zone;
    lv_obj_t* time;
    ui::ListRow row;
  };
  std::vector<std::string>& zones;
  lv_obj_t* list = nullptr;
  std::vector<Entry> entries;
};

class TimerPage : public Page {
 public:
  std::string title() const override { return "Timer"; }
  void build() override;
  void onShow() override { update(); }
  void onEvent(const Event& event) override;

 private:
  void update();
  void rebuildControls();

  lv_obj_t* ring = nullptr;
  lv_obj_t* reading = nullptr;
  lv_obj_t* caption = nullptr;
  lv_obj_t* controls = nullptr;
  lv_obj_t* presets = nullptr;
};

class StopwatchPage : public Page {
 public:
  std::string title() const override { return "Stopwatch"; }
  void build() override;
  void onShow() override { update(); }
  void onEvent(const Event& event) override;

 private:
  void update();
  void rebuildControls();

  lv_obj_t* reading = nullptr;
  lv_obj_t* controls = nullptr;
  std::unique_ptr<ui::VirtualList> laps;
};

class AlarmsPage : public Page {
 public:
  std::string title() const override { return "Alarms"; }
  void build() override;
  void onShow() override { rebuild(); }
  void onEvent(const Event& event) override;

 private:
  void rebuild();
  lv_obj_t* list = nullptr;
};

class AlarmEditPage : public Page {
 public:
  explicit AlarmEditPage(Alarm edited) : alarm(std::move(edited)) {}
  std::string title() const override { return alarm.id == 0 ? "New alarm" : "Edit alarm"; }
  void build() override;

 private:
  void editTime();
  void showTime();

  Alarm alarm;
  lv_obj_t* time = nullptr;
};

}  // namespace cyborg
