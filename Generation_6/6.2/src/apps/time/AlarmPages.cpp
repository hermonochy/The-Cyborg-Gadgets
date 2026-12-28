#include "../../AppKit.h"
#include "TimePages.h"

namespace cyborg {

void AlarmsPage::build() {
  list = ui::scrollColumn(content());
  addAction(icons::plus, [this] {
    if (system().alarms.all().size() >= maximumAlarms) {
      system().shell.toast("There is room for " + std::to_string(maximumAlarms) + " alarms");
      return;
    }
    const CivilTime now = system().time.now();
    Alarm alarm;
    alarm.hour = static_cast<uint8_t>((now.hour + 1) % 24);
    app().show<AlarmEditPage>(alarm);
  });
}

void AlarmsPage::onEvent(const Event& event) {
  if (event.type == EventType::AlarmsChanged || event.type == EventType::TimeChanged) rebuild();
}

void AlarmsPage::rebuild() {
  const int position = lv_obj_get_scroll_y(list);
  lv_obj_clean(list);
  const std::vector<Alarm>& alarms = system().alarms.all();
  if (alarms.empty()) ui::emptyState(list, icons::alarm, "No alarms", "Tap + to add one. Alarms also ring from sleep, but not when the watch is switched off.");
  for (const Alarm& alarm : alarms) {
    CivilTime time;
    time.hour = alarm.hour;
    time.minute = alarm.minute;
    lv_obj_t* row = ui::row(list, 0);
    lv_obj_set_height(row, 92);
    lv_obj_set_style_bg_color(row, color(colors::surface), 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(row, layout::radius, 0);
    lv_obj_set_style_pad_left(row, 18, 0);
    lv_obj_add_style(row, Theme::instance().pressed(), LV_STATE_PRESSED);
    ui::onClick(row, [this, alarm] { app().show<AlarmEditPage>(alarm); });
    lv_obj_t* texts = ui::column(row, 0);
    ui::grow(texts);
    ui::label(texts, system().time.formatTime(time), fonts::number, alarm.enabled ? colors::text : colors::faint);
    std::string detail = alarm.snoozedUntilUtc > 0 ? "Snoozed until " + system().time.formatTime(system().time.localAt(alarm.snoozedUntilUtc))
                                                   : describeWeekdays(alarm.weekdays);
    if (!alarm.label.empty()) detail = alarm.label + ", " + detail;
    ui::label(texts, detail, fonts::caption, colors::muted);
    lv_obj_t* holder = ui::box(row);
    lv_obj_set_size(holder, 104, layout::rowHeight);
    lv_obj_t* toggle = ui::toggleRow(holder, nullptr, "", alarm.enabled, [this, id = alarm.id](bool on) { system().alarms.setEnabled(id, on); });
    lv_obj_set_style_bg_opa(lv_obj_get_parent(toggle), LV_OPA_TRANSP, 0);
  }
  lv_obj_update_layout(list);
  lv_obj_scroll_to_y(list, position, LV_ANIM_OFF);
}

void AlarmEditPage::build() {
  lv_obj_t* list = ui::scrollColumn(content());
  lv_obj_t* face = ui::box(list);
  lv_obj_set_size(face, LV_PCT(100), 96);
  lv_obj_set_style_radius(face, layout::radius, 0);
  lv_obj_add_style(face, Theme::instance().pressed(), LV_STATE_PRESSED);
  time = ui::label(face, "", fonts::numberLarge);
  lv_obj_center(time);
  ui::onClick(face, [this] { editTime(); });
  showTime();

  lv_obj_t* days = ui::row(list, 4);
  for (int step = 1; step <= 7; ++step) {
    const int day = step % 7;
    const auto lookFor = [this, day] { return alarm.weekdays >> day & 1 ? ui::ButtonLook::Primary : ui::ButtonLook::Secondary; };
    lv_obj_t* button = ui::button(days, std::string(1, TimeService::weekdayName(day)[0]), lookFor(), nullptr);
    ui::grow(button);
    lv_obj_set_style_pad_hor(button, 0, 0);
    ui::onClick(button, [this, button, day, lookFor] {
      alarm.weekdays ^= 1 << day;
      ui::setLook(button, lookFor());
    });
  }
  ui::paragraph(list, "Choose days to repeat it, or none to ring once.", fonts::caption);

  const ui::ListRow label = ui::listRow(list, icons::edit, "Label", alarm.label.empty() ? "None" : alarm.label, [] {});
  ui::onClick(label.root, [this, label] {
    ui::dialogs::TextOptions options;
    options.initial = alarm.label;
    options.longest = 40;
    ui::dialogs::enterText("Alarm label", options, [this, label](const std::string& text) {
      alarm.label = text;
      ui::setDetail(label, text.empty() ? "None" : text);
    });
  });
  ui::button(list, "Save", ui::ButtonLook::Primary, [this] {
    alarm.enabled = true;
    system().alarms.save(alarm);
    back();
  });
  lv_obj_set_width(lv_obj_get_child(list, -1), LV_PCT(100));
  if (alarm.id != 0) {
    lv_obj_set_width(ui::button(list, "Delete", ui::ButtonLook::Secondary,
                                [this] {
                                  system().alarms.remove(alarm.id);
                                  back();
                                },
                                icons::trash),
                     LV_PCT(100));
  }
}

void AlarmEditPage::showTime() {
  CivilTime value;
  value.hour = alarm.hour;
  value.minute = alarm.minute;
  ui::setText(time, system().time.formatTime(value));
}

void AlarmEditPage::editTime() {
  ui::dialogs::enterTime("Alarm time", alarm.hour, alarm.minute, system().settings.get().use24Hour, [this](int hour, int minute) {
    alarm.hour = static_cast<uint8_t>(hour);
    alarm.minute = static_cast<uint8_t>(minute);
    showTime();
  });
}

}  // namespace cyborg
