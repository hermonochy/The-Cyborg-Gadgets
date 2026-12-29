#include <algorithm>
#include <optional>

#include "../AppKit.h"

namespace cyborg {

namespace {

constexpr int columns = 7;
constexpr int rows = 6;
constexpr int headingHeight = 28;
constexpr int firstYear = 2020;
constexpr int lastYear = 2099;

struct ReminderChoice {
  const char* name;
  int minutes;
};
constexpr ReminderChoice reminderChoices[] = {{"No reminder", -1},   {"At the start", 0},   {"5 minutes before", 5}, {"10 minutes before", 10},
                                              {"30 minutes before", 30}, {"1 hour before", 60}, {"1 day before", 1440},  {"1 week before", 10080}};

std::string describeReminder(int minutes) {
  for (const ReminderChoice& choice : reminderChoices) {
    if (choice.minutes == minutes) return choice.name;
  }
  return std::to_string(minutes) + " minutes before";
}

CivilTime atMinute(int minuteOfDay) {
  CivilTime time;
  time.hour = minuteOfDay / 60;
  time.minute = minuteOfDay % 60;
  return time;
}

class EventEditPage : public Page {
 public:
  explicit EventEditPage(CalendarEvent edited) : event(std::move(edited)) {}
  std::string title() const override { return event.id == 0 ? "New event" : "Edit event"; }

  void build() override {
    lv_obj_t* list = ui::scrollColumn(content());
    name = ui::listRow(list, icons::edit, "Title", " ", [this] { editText("Title", event.title, 60); });
    ui::toggleRow(list, icons::sun, "All day", event.allDay, [this](bool allDay) {
      event.allDay = allDay;
      update();
    });
    date = ui::listRow(list, icons::calendar, "Date", " ", [this] {
      ui::dialogs::enterDate("Date", event.year, event.month, event.day, [this](int year, int month, int day) {
        event.year = year;
        event.month = month;
        event.day = day;
        update();
      });
    });
    start = ui::listRow(list, icons::clock, "Starts", " ", [this] {
      enterTime("Starts", event.startMinute, [this](uint16_t minute) {
        const int length = std::max(0, event.endMinute - event.startMinute);
        event.startMinute = minute;
        event.endMinute = static_cast<uint16_t>(std::min(minute + length, 24 * 60 - 1));
      });
    });
    end = ui::listRow(list, icons::clock, "Ends", " ", [this] {
      enterTime("Ends", event.endMinute, [this](uint16_t minute) { event.endMinute = std::max(minute, event.startMinute); });
    });
    reminder = ui::listRow(list, icons::bell, "Reminder", " ", [this] {
      std::vector<std::string> names;
      int selected = -1;
      for (const ReminderChoice& choice : reminderChoices) {
        if (choice.minutes == event.reminderMinutes) selected = static_cast<int>(names.size());
        names.push_back(choice.name);
      }
      ui::dialogs::pick("Reminder", names, selected, [this](int index) {
        event.reminderMinutes = reminderChoices[index].minutes;
        update();
      });
    });
    notes = ui::listRow(list, icons::notes, "Description", " ", [this] { editText("Description", event.description, 400); });
    lv_obj_set_width(ui::button(list, "Save", ui::ButtonLook::Primary, [this] { save(); }), LV_PCT(100));
    if (event.id != 0) {
      lv_obj_set_width(ui::button(list, "Delete", ui::ButtonLook::Secondary, [this] {
        ui::dialogs::confirm("Delete event?", event.title, "Delete", true, [this] {
          system().calendar.remove(event.id);
          back();
        });
      }, icons::trash), LV_PCT(100));
    }
    update();
  }

 private:
  void editText(const std::string& caption, std::string& target, size_t longest) {
    ui::dialogs::TextOptions options;
    options.initial = target;
    options.longest = longest;
    ui::dialogs::enterText(caption, options, [this, &target](const std::string& text) {
      target = text;
      update();
    });
  }

  void enterTime(const char* caption, int minuteOfDay, std::function<void(uint16_t)> apply) {
    ui::dialogs::enterTime(caption, minuteOfDay / 60, minuteOfDay % 60, system().settings.get().use24Hour, [this, apply = std::move(apply)](int hour, int minute) {
      apply(static_cast<uint16_t>(hour * 60 + minute));
      update();
    });
  }

  void save() {
    if (event.title.empty()) {
      system().shell.toast("Give the event a title");
      return;
    }
    event.reminderHandled = false;
    if (system().calendar.save(event) == 0) {
      system().shell.toast("The calendar is full");
      return;
    }
    back();
  }

  void update() {
    CivilTime day;
    day.year = event.year;
    day.month = event.month;
    day.day = event.day;
    day.weekday = weekdayOf(event.year, event.month, event.day);
    ui::setDetail(name, event.title.empty() ? "Required" : event.title);
    ui::setDetail(date, TimeService::formatLongDate(day) + " " + std::to_string(event.year));
    ui::setDetail(start, system().time.formatTime(atMinute(event.startMinute)));
    ui::setDetail(end, system().time.formatTime(atMinute(event.endMinute)));
    for (const ui::ListRow& row : {start, end}) lv_obj_set_flag(row.root, LV_OBJ_FLAG_HIDDEN, event.allDay);
    ui::setDetail(reminder, describeReminder(event.reminderMinutes) + (event.allDay && event.reminderMinutes >= 0 ? ", counted from 9:00" : ""));
    ui::setDetail(notes, event.description.empty() ? "None" : event.description);
  }

  CalendarEvent event;
  ui::ListRow name, date, start, end, reminder, notes;
};

class DayPage : public Page {
 public:
  DayPage(int chosenYear, int chosenMonth, int chosenDay) : year(chosenYear), month(chosenMonth), day(chosenDay) {}

  std::string title() const override {
    return std::string(TimeService::weekdayName(weekdayOf(year, month, day))).substr(0, 3) + " " + std::to_string(day) + " " +
           std::string(TimeService::monthName(month)).substr(0, 3);
  }

  void build() override {
    list = ui::scrollColumn(content());
    addAction(icons::plus, [this] {
      CalendarEvent event;
      event.year = year;
      event.month = month;
      event.day = day;
      const CivilTime now = system().time.now();
      event.startMinute = static_cast<uint16_t>(std::min(now.hour + 1, 22) * 60);
      event.endMinute = event.startMinute + 60;
      app().show<EventEditPage>(event);
    });
  }

  void onShow() override {
    lv_obj_clean(list);
    const std::vector<const CalendarEvent*> events = system().calendar.eventsOn(year, month, day);
    if (events.empty()) ui::emptyState(list, icons::calendar, "Nothing planned", "Tap + to add an event.");
    for (const CalendarEvent* event : events) {
      const std::string when = event->allDay ? "All day"
                                             : system().time.formatTime(atMinute(event->startMinute)) + " to " + system().time.formatTime(atMinute(event->endMinute));
      ui::listRow(list, event->reminderMinutes >= 0 ? icons::bell : icons::calendar, event->title, when, [this, copy = *event] { app().show<EventEditPage>(copy); });
    }
  }

 private:
  int year, month, day;
  lv_obj_t* list = nullptr;
};

class MonthPage : public Page {
 public:
  explicit MonthPage(std::optional<CivilTime> shown) {
    const CivilTime start = shown ? *shown : System::instance().time.now();
    year = start.year;
    month = start.month;
  }
  std::string title() const override { return std::string(TimeService::monthName(month)).substr(0, 3) + " " + std::to_string(year); }

  void build() override {
    addAction(icons::arrowLeft, [this] { turn(-1); });
    addAction(icons::arrowRight, [this] { turn(1); });
    grid = ui::box(content());
    lv_obj_add_flag(grid, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(grid, LV_OBJ_FLAG_GESTURE_BUBBLE);
    ui::on(grid, LV_EVENT_DRAW_MAIN, [this](lv_event_t* event) { draw(event); });
    ui::on(grid, LV_EVENT_GESTURE, [this](lv_event_t*) {
      const lv_dir_t direction = lv_indev_get_gesture_dir(lv_indev_active());
      if (direction == LV_DIR_LEFT) turn(1);
      if (direction == LV_DIR_RIGHT) turn(-1);
      lv_indev_wait_release(lv_indev_active());
    });
    ui::on(grid, LV_EVENT_CLICKED, [this](lv_event_t*) {
      if (const int day = dayAtFinger()) app().show<DayPage>(year, month, day);
    });
    footer = ui::button(content(), "", ui::ButtonLook::Quiet, [this] {
      const CivilTime now = system().time.now();
      if (year == now.year && month == now.month) {
        app().show<DayPage>(now.year, now.month, now.day);
      } else {
        year = now.year;
        month = now.month;
        update();
      }
    });
    lv_label_set_long_mode(lv_obj_get_child(footer, 0), LV_LABEL_LONG_MODE_WRAP);
    // The footer moves beside the month when the screen is wide.
    ui::fit(footer, [this] {
      const bool isWide = layout::isLandscape();
      gridWidth = isWide ? 344 : layout::width - 2 * 10;
      cellHeight = isWide ? 45 : 48;
      lv_obj_set_size(grid, gridWidth, headingHeight + rows * cellHeight);
      lv_obj_set_pos(grid, isWide ? 16 : 10, 0);
      lv_obj_set_size(footer, isWide ? 128 : 260, isWide ? 160 : layout::touchSize);
      lv_obj_set_width(lv_obj_get_child(footer, 0), isWide ? 116 : LV_SIZE_CONTENT);
      lv_obj_set_style_text_align(footer, LV_TEXT_ALIGN_CENTER, 0);
      lv_obj_set_pos(footer, isWide ? 366 : (layout::width - 260) / 2, isWide ? 60 : headingHeight + rows * cellHeight + 4);
    });
  }

  void onShow() override { update(); }
  void onEvent(const Event& event) override {
    if (event.type == EventType::CalendarChanged || event.type == EventType::TimeChanged || event.type == EventType::MinuteChanged) update();
  }

  int year;
  int month;

 private:
  int firstColumn() const { return (weekdayOf(year, month, 1) + 6) % 7; }  // Weeks start on Monday.

  int dayAtFinger() const {
    lv_point_t point;
    lv_area_t area;
    lv_indev_get_point(lv_indev_active(), &point);
    lv_obj_get_coords(grid, &area);
    const int row = (point.y - area.y1 - headingHeight) / cellHeight, column = (point.x - area.x1) * columns / gridWidth;
    const int day = row * columns + column - firstColumn() + 1;
    return point.y >= area.y1 + headingHeight && day >= 1 && day <= daysInMonth(year, month) ? day : 0;
  }

  void turn(int direction) {
    const int index = std::clamp(year * 12 + month - 1 + direction, firstYear * 12, lastYear * 12 + 11);
    year = index / 12;
    month = index % 12 + 1;
    update();
  }

  void update() {
    const CivilTime now = system().time.now();
    setTitle(title());
    marked = system().calendar.daysWithEvents(year, month);
    today = year == now.year && month == now.month ? now.day : 0;
    const CalendarEvent* next = system().calendar.nextEvent();
    ui::setButtonText(footer, !today ? "Back to today" : next ? next->title : "Nothing coming up", !today ? icons::calendar : next ? icons::bell : nullptr);
    lv_obj_invalidate(grid);
  }

  void draw(lv_event_t* event) const {
    lv_area_t area;
    lv_obj_get_coords(grid, &area);
    lv_layer_t* layer = lv_event_get_layer(event);
    lv_draw_label_dsc_t text;
    lv_draw_label_dsc_init(&text);
    text.align = LV_TEXT_ALIGN_CENTER;
    text.text_local = true;
    const auto write = [&](const char* content, int column, int top, const lv_font_t* font, lv_color_t textColor) {
      text.font = font;
      text.color = textColor;
      text.text = content;
      const lv_area_t cell = {area.x1 + column * gridWidth / columns, top, area.x1 + (column + 1) * gridWidth / columns - 1, top + lv_font_get_line_height(font)};
      lv_draw_label(layer, &text, &cell);
    };
    static constexpr const char* names[] = {"Mo", "Tu", "We", "Th", "Fr", "Sa", "Su"};
    for (int column = 0; column < columns; ++column) write(names[column], column, area.y1, fonts::caption, color(colors::faint));

    lv_draw_rect_dsc_t dot;
    lv_draw_rect_dsc_init(&dot);
    dot.radius = LV_RADIUS_CIRCLE;
    for (int day = 1; day <= daysInMonth(year, month); ++day) {
      const int cell = firstColumn() + day - 1, column = cell % columns, top = area.y1 + headingHeight + cell / columns * cellHeight;
      const int middle = area.x1 + column * gridWidth / columns + gridWidth / columns / 2;
      const bool isToday = day == today;
      if (isToday) {
        dot.bg_color = Theme::instance().accent();
        const lv_area_t spot = {middle - 21, top, middle + 21, top + 42};
        lv_draw_rect(layer, &dot, &spot);
      }
      write(std::to_string(day).c_str(), column, top + 5, fonts::body, isToday ? lv_color_black() : color(column >= 5 ? colors::muted : colors::text));
      if (marked >> (day - 1) & 1) {
        dot.bg_color = isToday ? lv_color_black() : Theme::instance().accent();
        const lv_area_t spot = {middle - 3, top + 35, middle + 3, top + 41};
        lv_draw_rect(layer, &dot, &spot);
      }
    }
  }

  int gridWidth = 0;
  int cellHeight = 48;
  lv_obj_t* grid = nullptr;
  lv_obj_t* footer = nullptr;
  uint32_t marked = 0;
  int today = 0;
};

class CalendarApp : public App {
 public:
  void onOpen(const LaunchArguments&) override { page = &show<MonthPage>(shown); }
  void saveState(JsonObject state) const override {
    state["year"] = page->year;
    state["month"] = page->month;
  }
  void restoreState(JsonObjectConst state) override {
    CivilTime month;
    month.year = std::clamp(state["year"] | firstYear, firstYear, lastYear);
    month.month = std::clamp(state["month"] | 1, 1, 12);
    shown = month;
  }

 private:
  std::optional<CivilTime> shown;
  MonthPage* page = nullptr;
};

const AppRegistration registration({"calendar", "Calendar", icons::calendar, 15, [] { return std::make_unique<CalendarApp>(); }});

}  // namespace

}  // namespace cyborg
