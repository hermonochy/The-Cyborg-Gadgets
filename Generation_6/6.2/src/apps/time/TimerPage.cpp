#include "../../AppKit.h"
#include "TimePages.h"

namespace cyborg {

namespace {

constexpr int ringSize = 268;
constexpr int ringSteps = 1000;
constexpr uint32_t presetMinutes[] = {1, 3, 5, 10, 25};

}  // namespace

void TimerPage::build() {
  lv_obj_t* column = ui::column(content(), 12);
  lv_obj_set_flex_align(column, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_t* face = ui::box(column);
  lv_obj_set_size(face, ringSize, ringSize);
  ring = lv_arc_create(face);
  lv_obj_remove_style_all(ring);
  lv_obj_set_size(ring, ringSize, ringSize);
  lv_arc_set_rotation(ring, 270);
  lv_arc_set_bg_angles(ring, 0, 360);
  lv_arc_set_range(ring, 0, ringSteps);
  lv_obj_set_style_arc_width(ring, 12, 0);
  lv_obj_set_style_arc_color(ring, color(colors::raised), 0);
  lv_obj_set_style_arc_width(ring, 12, LV_PART_INDICATOR);
  lv_obj_set_style_arc_rounded(ring, true, LV_PART_INDICATOR);
  lv_obj_add_style(ring, Theme::instance().accentLine(), LV_PART_INDICATOR);
  lv_obj_remove_flag(ring, LV_OBJ_FLAG_CLICKABLE);
  reading = ui::label(face, "", fonts::numberLarge);
  lv_obj_align(reading, LV_ALIGN_CENTER, 0, -6);
  caption = ui::label(face, "", fonts::caption, colors::muted);
  lv_obj_align(caption, LV_ALIGN_CENTER, 0, 50);
  ui::onClick(face, [this] {
    if (system().timer.state() != RunState::Idle) return;
    ui::dialogs::enterDuration("Timer", system().timer.durationSeconds(), [this](uint32_t seconds) { system().timer.start(seconds); });
  });
  presets = ui::row(column, 6);
  controls = ui::row(column, 24);
  ui::fit(column, [this, column] {
    const bool isWide = layout::isLandscape();
    lv_obj_set_flex_flow(column, isWide ? LV_FLEX_FLOW_ROW : LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_left(column, isWide ? 24 : 0, 0);
    lv_obj_set_flex_flow(presets, isWide ? LV_FLEX_FLOW_ROW_WRAP : LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_row(presets, 8, 0);
    lv_obj_set_style_pad_column(column, 26, 0);
    lv_obj_set_width(presets, isWide ? 160 : 382);
    lv_obj_set_width(controls, isWide ? 170 : LV_PCT(100));
  });
  for (const uint32_t minutes : presetMinutes) {
    lv_obj_t* preset = ui::button(presets, std::to_string(minutes), ui::ButtonLook::Secondary, [this, minutes] { system().timer.start(minutes * 60); });
    lv_obj_set_width(preset, 70);
    lv_obj_set_style_pad_hor(preset, 4, 0);
  }
  lv_obj_set_flex_align(controls, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  rebuildControls();
  every(100, [this] { update(); });
}

void TimerPage::onEvent(const Event& event) {
  if (event.type != EventType::TimerChanged) return;
  rebuildControls();
  update();
}

void TimerPage::rebuildControls() {
  TimerService& timer = system().timer;
  lv_obj_clean(controls);
  const bool isIdle = timer.state() == RunState::Idle;
  lv_obj_set_flag(presets, LV_OBJ_FLAG_HIDDEN, !isIdle);
  lv_obj_set_flag(controls, LV_OBJ_FLAG_HIDDEN, isIdle);
  if (isIdle) return;
  ui::iconButton(controls, icons::restart, ui::ButtonLook::Secondary, [this] { system().timer.reset(); }, 74);
  if (timer.state() == RunState::Running) {
    ui::iconButton(controls, icons::pause, ui::ButtonLook::Primary, [this] { system().timer.pause(); }, 74);
  } else {
    ui::iconButton(controls, icons::play, ui::ButtonLook::Primary, [this] { system().timer.resume(); }, 74);
  }
}

void TimerPage::update() {
  const TimerService& timer = system().timer;
  const int64_t remaining = timer.remainingMs();
  // Rounded up, so that zero appears at the moment it rings.
  ui::setText(reading, formatDuration((remaining + 999) / 1000 * 1000));
  lv_arc_set_value(ring, static_cast<int32_t>(remaining * ringSteps / (static_cast<int64_t>(timer.durationSeconds()) * 1000)));
  switch (timer.state()) {
    case RunState::Idle:
      ui::setText(caption, "tap to set, or minutes:");
      break;
    case RunState::Paused:
      ui::setText(caption, "paused");
      break;
    case RunState::Running:
      ui::setText(caption, "until " + system().time.formatTime(system().time.localAt((system().time.nowUtcMs() + remaining) / 1000)));
      break;
  }
}

}  // namespace cyborg
