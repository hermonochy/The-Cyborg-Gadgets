#include "CalendarService.h"

#include <algorithm>

#include "../config/Icons.h"

namespace cyborg {

namespace {

constexpr const char* storeName = "calendar";

int64_t sortKey(const CalendarEvent& event) {
  return daysFromCivil(event.year, event.month, event.day) * 1440 + (event.allDay ? -1 : event.startMinute);
}

}  // namespace

CalendarService::CalendarService(EventBus& eventBus, Scheduler& deadlineScheduler, TimeService& timeService,
                                 NotificationService& notificationService, JsonStore& jsonStore)
    : events(eventBus), scheduler(deadlineScheduler), time(timeService), notifications(notificationService), store(jsonStore) {}

void CalendarService::begin() {
  JsonDocument document(LargeJsonAllocator::instance());
  if (store.load(storeName, document)) {
    for (const JsonObjectConst item : document["events"].as<JsonArrayConst>()) {
      CalendarEvent event;
      event.id = item["id"] | 0u;
      event.title = item["title"] | "";
      event.description = item["description"] | "";
      event.year = item["year"] | 0;
      event.month = item["month"] | 0;
      event.day = item["day"] | 0;
      event.allDay = item["allDay"] | false;
      event.startMinute = item["start"] | 0;
      event.endMinute = item["end"] | 0;
      event.reminderMinutes = item["reminder"] | -1;
      event.reminderHandled = item["reminded"] | false;
      if (event.id == 0 || event.month < 1 || event.month > 12 || event.day < 1 || event.day > 31) continue;
      lastId = std::max(lastId, event.id);
      entries.push_back(std::move(event));
    }
  }
  scheduler.add(
      [this](int64_t) {
        int64_t earliest = noDeadline;
        for (const CalendarEvent& event : entries) {
          if (event.reminderMinutes >= 0 && !event.reminderHandled) earliest = std::min(earliest, reminderUtc(event) * 1000);
        }
        return earliest;
      },
      [this](int64_t nowMs) { remindDue(nowMs); }, true);
}

int64_t CalendarService::startUtc(const CalendarEvent& event) const {
  CivilTime start;
  start.year = event.year;
  start.month = event.month;
  start.day = event.day;
  start.hour = event.allDay ? 0 : event.startMinute / 60;
  start.minute = event.allDay ? 0 : event.startMinute % 60;
  return time.localZone().toUtc(start);
}

int64_t CalendarService::reminderUtc(const CalendarEvent& event) const {
  return startUtc(event) + (event.allDay ? allDayReminderMinute * 60 : 0) - event.reminderMinutes * 60;
}

void CalendarService::remindDue(int64_t nowUtcMs) {
  const int64_t now = nowUtcMs / 1000;
  for (CalendarEvent& event : entries) {
    if (event.reminderMinutes < 0 || event.reminderHandled || reminderUtc(event) > now) continue;
    event.reminderHandled = true;
    const CivilTime start = time.localAt(startUtc(event));
    const std::string when = event.allDay ? TimeService::formatLongDate(start) : time.formatTime(start);
    if (startUtc(event) + secondsPerDay < now) {
      notifications.post(icons::calendar, event.title, "Missed: " + when, "calendar");
      continue;
    }
    Alert alert;
    alert.kind = AlertKind::Reminder;
    alert.sourceId = event.id;
    alert.title = event.title;
    alert.message = when;
    notifications.raise(std::move(alert));
  }
  changed();
}

uint32_t CalendarService::save(CalendarEvent event) {
  event.reminderHandled = event.reminderMinutes < 0 || reminderUtc(event) <= time.nowUtc();
  const auto existing = std::find_if(entries.begin(), entries.end(), [&event](const CalendarEvent& item) { return item.id == event.id; });
  if (event.id != 0 && existing != entries.end()) {
    *existing = event;
  } else {
    if (entries.size() >= maximumEvents) return 0;
    event.id = ++lastId;
    entries.push_back(event);
  }
  changed();
  return event.id;
}

void CalendarService::remove(uint32_t id) {
  entries.erase(std::remove_if(entries.begin(), entries.end(), [id](const CalendarEvent& event) { return event.id == id; }), entries.end());
  changed();
}

const CalendarEvent* CalendarService::find(uint32_t id) const {
  const auto found = std::find_if(entries.begin(), entries.end(), [id](const CalendarEvent& event) { return event.id == id; });
  return found == entries.end() ? nullptr : &*found;
}

std::vector<const CalendarEvent*> CalendarService::eventsOn(int year, int month, int day) const {
  std::vector<const CalendarEvent*> result;
  for (const CalendarEvent& event : entries) {
    if (event.year == year && event.month == month && event.day == day) result.push_back(&event);
  }
  return result;
}

uint32_t CalendarService::daysWithEvents(int year, int month) const {
  uint32_t days = 0;
  for (const CalendarEvent& event : entries) {
    if (event.year == year && event.month == month) days |= 1u << (event.day - 1);
  }
  return days;
}

const CalendarEvent* CalendarService::nextEvent() const {
  const int64_t now = time.nowUtc();
  for (const CalendarEvent& event : entries) {
    if (startUtc(event) + (event.allDay ? secondsPerDay : 0) > now) return &event;
  }
  return nullptr;
}

void CalendarService::changed() {
  std::sort(entries.begin(), entries.end(), [](const CalendarEvent& a, const CalendarEvent& b) { return sortKey(a) < sortKey(b); });
  JsonDocument document(LargeJsonAllocator::instance());
  JsonArray items = document["events"].to<JsonArray>();
  for (const CalendarEvent& event : entries) {
    JsonObject item = items.add<JsonObject>();
    item["id"] = event.id;
    item["title"] = event.title;
    item["description"] = event.description;
    item["year"] = event.year;
    item["month"] = event.month;
    item["day"] = event.day;
    item["allDay"] = event.allDay;
    item["start"] = event.startMinute;
    item["end"] = event.endMinute;
    item["reminder"] = event.reminderMinutes;
    item["reminded"] = event.reminderHandled;
  }
  store.save(storeName, document);
  scheduler.invalidate();
  events.post({EventType::CalendarChanged});
}

}  // namespace cyborg
