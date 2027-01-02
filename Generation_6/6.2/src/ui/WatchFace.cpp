#include "WatchFace.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "../core/System.h"
#include "Widgets.h"

namespace cyborg {

namespace {


std::string nextThing(System& system) {
  if (system.timer.state() == RunState::Running) return std::string(icons::hourglass) + " " + formatDuration(system.timer.remainingMs());
  if (system.stopwatch.state() == RunState::Running) return std::string(icons::stopwatch) + " " + formatDuration(system.stopwatch.elapsedMs());
  const int64_t now = system.time.nowUtc(), alarm = system.alarms.nextRing();
  const CalendarEvent* event = system.calendar.nextEvent();
  const int64_t eventStart = event ? system.calendar.startUtc(*event) : noDeadline;
  if (alarm != noDeadline && alarm <= eventStart && alarm - now < secondsPerDay) {
    return std::string(icons::alarm) + " " + system.time.formatTime(system.time.localAt(alarm));
  }
  if (event && eventStart - now < secondsPerDay) {
    const std::string when = event->allDay ? "Today" : system.time.formatTime(system.time.localAt(eventStart));
    const bool isSecret = system.lock.isLocked() && !system.settings.get().showsMessagesWhenLocked;
    return std::string(icons::calendar) + " " + when + (isSecret ? "" : "  " + event->title);
  }
  return "";
}

std::string shortDate(const CivilTime& now) {
  return std::string(TimeService::weekdayName(now.weekday)).substr(0, 3) + " " + std::to_string(now.day) + " " +
         std::string(TimeService::monthName(now.month)).substr(0, 3);
}

lv_obj_t* arc(lv_obj_t* parent, int size, int width, int start, int sweep, bool isAccent) {
  lv_obj_t* object = lv_arc_create(parent);
  lv_obj_remove_style_all(object);
  lv_obj_set_size(object, size, size);
  lv_arc_set_bg_angles(object, start, start + sweep);
  lv_arc_set_range(object, 0, 1000);
  lv_obj_set_style_arc_width(object, width, 0);
  lv_obj_set_style_arc_color(object, color(colors::raised), 0);
  lv_obj_set_style_arc_width(object, width, LV_PART_INDICATOR);
  lv_obj_set_style_arc_rounded(object, true, 0);
  lv_obj_set_style_arc_rounded(object, true, LV_PART_INDICATOR);
  if (isAccent) {
    lv_obj_add_style(object, Theme::instance().accentLine(), LV_PART_INDICATOR);
  } else {
    lv_obj_set_style_arc_color(object, color(colors::muted), LV_PART_INDICATOR);
  }
  lv_obj_remove_flag(object, LV_OBJ_FLAG_CLICKABLE);
  return object;
}

void oneLine(lv_obj_t* text, int width) {
  lv_obj_set_width(text, width);
  lv_label_set_long_mode(text, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_set_height(text, lv_font_get_line_height(fonts::body));
  lv_obj_set_style_text_align(text, LV_TEXT_ALIGN_CENTER, 0);
}

// Large digits with a seconds bar whose sixty segments fill up over each minute.
class PulseFace : public WatchFace {
 public:
  void build(lv_obj_t* parent, System&) override {
    date = ui::accentLabel(parent, "", fonts::title);
    lv_obj_align(date, LV_ALIGN_CENTER, 0, -112);
    clock = ui::label(parent, "", fonts::clock);
    lv_obj_align(clock, LV_ALIGN_CENTER, 0, -22);
    half = ui::label(parent, "", fonts::caption, colors::muted);
    lv_obj_align(half, LV_ALIGN_CENTER, 0, 88);
    segments = ui::box(parent);
    lv_obj_set_size(segments, 60 * 6, 18);
    lv_obj_align(segments, LV_ALIGN_CENTER, 0, 58);
    ui::on(segments, LV_EVENT_DRAW_MAIN, [this](lv_event_t* event) { drawSegments(event); });
    next = ui::label(parent, "", fonts::body, colors::muted);
    oneLine(next, 330);
    lv_obj_align(next, LV_ALIGN_CENTER, 0, 134);
    battery = ui::label(parent, "", fonts::caption, colors::muted);
    lv_obj_align(battery, LV_ALIGN_CENTER, 0, 176);
  }

  void update(System& system) override {
    const CivilTime now = system.time.now();
    const bool use24Hour = system.settings.get().use24Hour;
    char text[8];
    snprintf(text, sizeof(text), use24Hour ? "%02d:%02d" : "%d:%02d", use24Hour ? now.hour : now.hour % 12 == 0 ? 12 : now.hour % 12, now.minute);
    ui::setText(clock, text);
    ui::setText(half, use24Hour ? "" : now.hour < 12 ? "AM" : "PM");
    ui::setText(date, shortDate(now));
    ui::setText(next, nextThing(system));
    const BatteryReading& reading = system.power.battery();
    ui::setText(battery, reading.present ? std::to_string(reading.percent) + "%" + (reading.charging ? " charging" : "") : "");
    if (second != now.second) {
      second = now.second;
      lv_obj_invalidate(segments);
    }
  }

 private:
  void drawSegments(lv_event_t* event) const {
    lv_area_t area;
    lv_obj_get_coords(segments, &area);
    lv_draw_rect_dsc_t shape;
    lv_draw_rect_dsc_init(&shape);
    for (int index = 0; index < 60; ++index) {
      const bool isFifth = index % 5 == 0;
      shape.bg_color = index <= second ? Theme::instance().accent() : color(colors::outline);
      const lv_area_t bar = {area.x1 + index * 6, isFifth ? area.y1 : area.y1 + 5, area.x1 + index * 6 + 2, area.y2 - (isFifth ? 0 : 5)};
      lv_draw_rect(lv_event_get_layer(event), &shape, &bar);
    }
  }

  lv_obj_t *clock = nullptr, *half = nullptr, *date = nullptr, *segments = nullptr, *next = nullptr, *battery = nullptr;
  int second = -1;
};

class OrbitFace : public WatchFace {
 public:
  void build(lv_obj_t* parent, System&) override {
    dial = std::make_unique<AnalogueDial>(parent, 394);
    lv_obj_align(dial->root(), LV_ALIGN_CENTER, 0, 0);
    date = ui::label(parent, "", fonts::body, colors::muted);
    lv_obj_align(date, LV_ALIGN_CENTER, 0, 76);
    lv_obj_move_to_index(date, 0);
    next = ui::label(parent, "", fonts::caption, colors::muted);
    oneLine(next, 210);
    lv_obj_align(next, LV_ALIGN_CENTER, 0, -76);
    lv_obj_move_to_index(next, 0);
  }

  void update(System& system) override {
    const CivilTime now = system.time.now();
    dial->setTime(now.hour, now.minute, now.second);
    ui::setText(date, shortDate(now));
    ui::setText(next, nextThing(system));
  }

 private:
  std::unique_ptr<AnalogueDial> dial;
  lv_obj_t *date = nullptr, *next = nullptr;
};

// Concentric rings for hours, minutes, seconds and charge around a compact readout.
class ReactorFace : public WatchFace {
 public:
  void build(lv_obj_t* parent, System&) override {
    rings[0] = arc(parent, 390, 12, 0, 360, true);
    rings[1] = arc(parent, 350, 12, 0, 360, true);
    rings[2] = arc(parent, 310, 5, 0, 360, false);
    for (lv_obj_t* ring : rings) {
      lv_obj_align(ring, LV_ALIGN_CENTER, 0, 0);
      lv_arc_set_rotation(ring, 270);
    }
    lv_obj_set_style_arc_opa(rings[1], LV_OPA_60, LV_PART_INDICATOR);
    clock = ui::label(parent, "", fonts::numberLarge);
    lv_obj_align(clock, LV_ALIGN_CENTER, 0, -14);
    seconds = ui::accentLabel(parent, "", fonts::numberSmall);
    lv_obj_align(seconds, LV_ALIGN_CENTER, 0, 38);
    date = ui::label(parent, "", fonts::body, colors::muted);
    lv_obj_align(date, LV_ALIGN_CENTER, 0, -72);
    battery = ui::label(parent, "", fonts::caption, colors::muted);
    lv_obj_align(battery, LV_ALIGN_CENTER, 0, 84);
    next = ui::label(parent, "", fonts::caption, colors::muted);
    oneLine(next, 200);
    lv_obj_align(next, LV_ALIGN_CENTER, 0, 114);
  }

  void update(System& system) override {
    const CivilTime now = system.time.now();
    const int sinceHour = now.minute * 60 + now.second;
    lv_arc_set_value(rings[0], sinceHour * 1000 / 3600);
    lv_arc_set_value(rings[1], ((now.hour % 12) * 3600 + sinceHour) * 1000 / 43200);
    lv_arc_set_value(rings[2], system.power.battery().percent * 10);
    ui::setText(clock, system.time.formatTime(now).substr(0, 5));
    char text[4];
    snprintf(text, sizeof(text), "%02d", now.second);
    ui::setText(seconds, text);
    ui::setText(date, shortDate(now));
    const BatteryReading& reading = system.power.battery();
    ui::setText(battery, reading.present ? std::to_string(reading.percent) + "%" : "");
    ui::setText(next, nextThing(system));
  }

 private:
  lv_obj_t* rings[3] = {};
  lv_obj_t *clock = nullptr, *seconds = nullptr, *date = nullptr, *battery = nullptr, *next = nullptr;
};

}  // namespace

AnalogueDial::AnalogueDial(lv_obj_t* parent, int size) : dial(ui::box(parent)) {
  lv_obj_set_size(dial, size, size);
  ui::on(dial, LV_EVENT_DRAW_MAIN, [this](lv_event_t* event) { draw(event); });
}

void AnalogueDial::setTime(int hour, int minute, int second) {
  const int value = (hour % 12) * 3600 + minute * 60 + second;
  if (value == seconds) return;
  seconds = value;
  lv_obj_invalidate(dial);
}

void AnalogueDial::draw(lv_event_t* event) const {
  lv_area_t area;
  lv_obj_get_coords(dial, &area);
  const float radius = lv_area_get_width(&area) / 2.0f;
  const float centerX = area.x1 + radius, centerY = area.y1 + radius;
  lv_layer_t* layer = lv_event_get_layer(event);
  lv_draw_line_dsc_t line;
  lv_draw_line_dsc_init(&line);

  const auto strike = [&](float turn, float from, float to, int width, lv_color_t strokeColor, bool rounded) {
    const float sine = std::sin(turn * 2 * pi), cosine = -std::cos(turn * 2 * pi);
    line.p1.x = std::lround(centerX + sine * radius * from);
    line.p1.y = std::lround(centerY + cosine * radius * from);
    line.p2.x = std::lround(centerX + sine * radius * to);
    line.p2.y = std::lround(centerY + cosine * radius * to);
    line.width = width;
    line.color = strokeColor;
    line.round_start = line.round_end = rounded;
    lv_draw_line(layer, &line);
  };
  for (int tick = 0; tick < 60; ++tick) {
    const bool isHour = tick % 5 == 0, isQuarter = tick % 15 == 0;
    strike(tick / 60.0f, isQuarter ? 0.84f : isHour ? 0.88f : 0.93f, 0.97f, isHour ? 5 : 2, color(isQuarter ? colors::text : isHour ? colors::muted : colors::outline), false);
  }
  const lv_color_t accent = Theme::instance().accent();
  strike(seconds / 43200.0f, -0.08f, 0.50f, 11, color(colors::text), true);
  strike(seconds % 3600 / 3600.0f, -0.08f, 0.76f, 7, color(colors::text), true);
  strike(seconds % 60 / 60.0f, -0.14f, 0.86f, 3, accent, true);
  lv_draw_rect_dsc_t hub;
  lv_draw_rect_dsc_init(&hub);
  hub.radius = LV_RADIUS_CIRCLE;
  hub.bg_color = accent;
  const lv_area_t hubArea = {static_cast<int32_t>(centerX) - 9, static_cast<int32_t>(centerY) - 9, static_cast<int32_t>(centerX) + 9, static_cast<int32_t>(centerY) + 9};
  lv_draw_rect(layer, &hub, &hubArea);
}

const WatchFaceInfo watchFaces[] = {
    {"Pulse", []() -> std::unique_ptr<WatchFace> { return std::make_unique<PulseFace>(); }},
    {"Orbit", []() -> std::unique_ptr<WatchFace> { return std::make_unique<OrbitFace>(); }},
    {"Reactor", []() -> std::unique_ptr<WatchFace> { return std::make_unique<ReactorFace>(); }},
};
const int watchFaceCount = sizeof(watchFaces) / sizeof(watchFaces[0]);

}  // namespace cyborg
