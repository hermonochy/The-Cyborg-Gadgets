#include <algorithm>
#include <cstdlib>

#include "../../AppKit.h"
#include "TimePages.h"

namespace cyborg {

namespace {

std::string describeDifference(int seconds) {
  if (seconds == 0) return "same time";
  const int minutes = std::abs(seconds) / 60;
  std::string text = std::to_string(minutes / 60);
  if (minutes % 60 != 0) text += ":" + std::string(minutes % 60 < 10 ? "0" : "") + std::to_string(minutes % 60);
  return text + (seconds > 0 ? " h ahead" : " h behind");
}

}  // namespace

void WorldClockPage::build() {
  list = ui::scrollColumn(content());
  addAction(icons::plus, [this] { addCity(); });
  every(1000, [this] { update(); });
  rebuild();
}

void WorldClockPage::rebuild() {
  lv_obj_clean(list);
  entries.clear();
  if (zones.empty()) ui::emptyState(list, icons::world, "No places yet", "Tap + to add a city.");
  for (const std::string& id : zones) {
    const ZoneInfo* info = findZone(id.c_str());
    if (!info) continue;
    Entry entry{TimeZone(info->rule), nullptr, ui::listRow(list, nullptr, info->city, " ", [this, id, city = std::string(info->city)] {
                  ui::dialogs::confirm(city, "Remove this place from the world clock?", "Remove", true, [this, id] {
                    zones.erase(std::remove(zones.begin(), zones.end(), id), zones.end());
                    rebuild();
                  });
                })};
    entry.time = entry.row.trailing;
    lv_obj_set_style_text_font(entry.time, fonts::numberSmall, 0);
    ui::setColor(entry.time, colors::text);
    entries.push_back(std::move(entry));
  }
  update();
}

void WorldClockPage::update() {
  const TimeService& time = system().time;
  const int64_t now = time.nowUtc();
  const CivilTime here = time.localAt(now);
  for (Entry& entry : entries) {
    const CivilTime there = entry.zone.toLocal(now);
    const int64_t days = daysFromCivil(there.year, there.month, there.day) - daysFromCivil(here.year, here.month, here.day);
    const std::string day = days == 0 ? "Today" : days > 0 ? "Tomorrow" : "Yesterday";
    ui::setText(entry.time, time.formatTime(there));
    ui::setDetail(entry.row, day + " " + std::to_string(there.day) + " " + std::string(TimeService::monthName(there.month)).substr(0, 3) + ", " +
                                 describeDifference(entry.zone.offsetAt(now) - time.localZone().offsetAt(now)));
  }
}

void WorldClockPage::addCity() {
  std::vector<std::string> names;
  auto ids = std::make_shared<std::vector<std::string>>();
  std::vector<std::pair<std::string, std::string>> cities;
  for (size_t index = 0; index < timeZoneCount; ++index) cities.emplace_back(timeZoneTable[index].city, timeZoneTable[index].id);
  std::sort(cities.begin(), cities.end());
  for (const auto& [city, id] : cities) {
    names.push_back(city);
    ids->push_back(id);
  }
  ui::dialogs::pick("Add a place", names, -1, [this, ids](int index) {
    if (std::find(zones.begin(), zones.end(), (*ids)[index]) == zones.end()) zones.push_back((*ids)[index]);
    rebuild();
  });
}

}  // namespace cyborg
