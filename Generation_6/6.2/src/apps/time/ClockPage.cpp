#include "../../AppKit.h"
#include "TimePages.h"

namespace cyborg {

void ClockPage::build() {
  lv_obj_t* list = ui::scrollColumn(content());
  lv_obj_t* display = ui::box(list);
  lv_obj_set_size(display, LV_PCT(100), 262);
  dial = std::make_unique<AnalogueDial>(display, 250);
  lv_obj_align(dial->root(), LV_ALIGN_CENTER, 0, 0);
  digital = ui::label(display, "", fonts::numberLarge);
  lv_obj_align(digital, LV_ALIGN_CENTER, 0, -34);
  date = ui::accentLabel(display, "");
  lv_obj_align(date, LV_ALIGN_CENTER, 0, 32);
  zone = ui::label(display, "", fonts::caption, colors::muted);
  lv_obj_align(zone, LV_ALIGN_CENTER, 0, 68);

  const ui::Segments style(list, {"Digital", "Analogue"}, 0, [this](int index) {
    isAnalogue = index == 1;
    update();
  });
  ui::listRow(list, icons::clock, "Set time", "", [this] {
    const CivilTime now = system().time.now();
    ui::dialogs::enterTime("Set time", now.hour, now.minute, system().settings.get().use24Hour, [this](int hour, int minute) {
      CivilTime changed = system().time.now();
      changed.hour = hour;
      changed.minute = minute;
      changed.second = 0;
      system().time.setLocal(changed);
    });
  });
  ui::listRow(list, icons::calendar, "Set date", "", [this] {
    const CivilTime now = system().time.now();
    ui::dialogs::enterDate("Set date", now.year, now.month, now.day, [this](int year, int month, int day) {
      CivilTime changed = system().time.now();
      changed.year = year;
      changed.month = month;
      changed.day = day;
      system().time.setLocal(changed);
    });
  });
  sync = ui::listRow(list, icons::sync, "Sync now", " ", [this] {
    if (system().wifi.isConnected()) {
      system().time.startNetworkSync();
    } else {
      system().shell.toast("Connect to Wi-Fi first");
    }
  });
  every(200, [this] { update(); });
  showSync();
}

void ClockPage::onEvent(const Event& event) {
  if (event.type == EventType::TimeChanged || event.type == EventType::WifiChanged) showSync();
}

void ClockPage::update() {
  const TimeService& time = system().time;
  const CivilTime now = time.now();
  lv_obj_set_flag(dial->root(), LV_OBJ_FLAG_HIDDEN, !isAnalogue);
  for (lv_obj_t* text : {digital, date, zone}) lv_obj_set_flag(text, LV_OBJ_FLAG_HIDDEN, isAnalogue);
  if (isAnalogue) {
    dial->setTime(now.hour, now.minute, now.second);
    return;
  }
  ui::setText(digital, time.formatTime(now, true).substr(0, 8));
  ui::setText(date, TimeService::formatLongDate(now));
  const ZoneInfo* info = findZone(system().settings.get().timeZone.c_str());
  ui::setText(zone, std::string(info ? info->city : "UTC") + (time.localZone().isSummerTimeAt(time.nowUtc()) ? ", summer time" : ""));
}

void ClockPage::showSync() {
  const TimeService& time = system().time;
  switch (time.syncState()) {
    case TimeSyncState::Never:
      ui::setDetail(sync, system().wifi.isConnected() ? "Not synchronised yet" : "Needs Wi-Fi");
      break;
    case TimeSyncState::Running:
      ui::setDetail(sync, "Asking the time servers...");
      break;
    case TimeSyncState::Succeeded:
      ui::setDetail(sync, "Synchronised at " + time.formatTime(time.localAt(time.lastSyncUtc())));
      break;
    case TimeSyncState::Failed:
      ui::setDetail(sync, "No time server answered");
      break;
  }
}

}  // namespace cyborg
