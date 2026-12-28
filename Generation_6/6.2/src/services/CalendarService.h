#pragma once

#include <string>
#include <vector>

#include "../core/CivilTime.h"
#include "JsonStore.h"
#include "NotificationService.h"
#include "TimeService.h"

namespace cyborg {

struct CalendarEvent {
  uint32_t id = 0;
  std::string title;
  std::string description;
  int year = 2026;
  int month = 1;
  int day = 1;
  bool allDay = false;
  uint16_t startMinute = 540;  // Minutes after midnight.
  uint16_t endMinute = 600;
  int32_t reminderMinutes = -1;  // Minutes before the start; negative for none.
  bool reminderHandled = false;
};

// Events are kept in local wall-clock time: a 9:00 event stays at 9:00 after a time zone change.
class CalendarService {
 public:
  static constexpr size_t maximumEvents = 500;
  static constexpr int allDayReminderMinute = 540;  // Reminders of all-day events count back from 09:00.

  CalendarService(EventBus& eventBus, Scheduler& deadlineScheduler, TimeService& timeService, NotificationService& notificationService,
                  JsonStore& jsonStore);

  void begin();

  uint32_t save(CalendarEvent event);  // Adds when id is zero. Returns zero when the calendar is full.
  void remove(uint32_t id);
  const CalendarEvent* find(uint32_t id) const;
  std::vector<const CalendarEvent*> eventsOn(int year, int month, int day) const;  // In order of start time.
  uint32_t daysWithEvents(int year, int month) const;                              // Bit 0 is the first of the month.
  const CalendarEvent* nextEvent() const;
  int64_t startUtc(const CalendarEvent& event) const;

 private:
  int64_t reminderUtc(const CalendarEvent& event) const;
  void remindDue(int64_t nowUtcMs);
  void changed();

  EventBus& events;
  Scheduler& scheduler;
  TimeService& time;
  NotificationService& notifications;
  JsonStore& store;
  std::vector<CalendarEvent> entries;
  uint32_t lastId = 0;
};

}  // namespace cyborg
