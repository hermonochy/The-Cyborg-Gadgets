#include "../../AppKit.h"
#include "TimePages.h"

namespace cyborg {

void StopwatchPage::build() {
  reading = ui::label(content(), "", fonts::numberLarge);
  controls = ui::row(content(), 24);
  lv_obj_set_flex_align(controls, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_t* holder = ui::box(content());
  // In landscape the laps sit beside the reading instead of below it.
  ui::fit(holder, [this, holder] {
    const bool isWide = layout::isLandscape();
    lv_obj_set_pos(holder, isWide ? 226 : 0, isWide ? 0 : 172);
    lv_obj_set_size(holder, isWide ? 276 : layout::width, layout::height - layout::contentTop - (isWide ? 0 : 172));
    lv_obj_align(reading, isWide ? LV_ALIGN_TOP_LEFT : LV_ALIGN_TOP_MID, isWide ? 20 : 0, isWide ? 50 : 2);
    lv_obj_set_width(controls, isWide ? 220 : LV_PCT(100));
    lv_obj_align(controls, isWide ? LV_ALIGN_TOP_LEFT : LV_ALIGN_TOP_MID, isWide ? 6 : 0, isWide ? 140 : 84);
    lv_obj_set_style_text_font(reading, isWide ? fonts::number : fonts::numberLarge, 0);
  });
  laps = std::make_unique<ui::VirtualList>(
      holder,
      [this](const ui::ListRow& row, size_t index) {
        const std::vector<int64_t>& times = system().stopwatch.laps();
        const size_t lap = times.size() - 1 - index;  // Newest first.
        const int64_t length = times[lap] - (lap == 0 ? 0 : times[lap - 1]);
        ui::setText(row.icon, icons::flag);
        ui::setText(row.title, "Lap " + std::to_string(lap + 1));
        ui::setDetail(row, "at " + formatDuration(times[lap], true));
        ui::setText(row.trailing, formatDuration(length, true));
      },
      [](size_t) {});
  rebuildControls();
  every(40, [this] { update(); });
}

void StopwatchPage::onEvent(const Event& event) {
  if (event.type != EventType::StopwatchChanged) return;
  rebuildControls();
  update();
}

void StopwatchPage::rebuildControls() {
  StopwatchService& watch = system().stopwatch;
  lv_obj_clean(controls);
  if (watch.state() == RunState::Running) {
    ui::iconButton(controls, icons::flag, ui::ButtonLook::Secondary, [this] {
      if (!system().stopwatch.lap()) system().shell.toast("The lap list is full");
    }, 74);
    ui::iconButton(controls, icons::pause, ui::ButtonLook::Primary, [this] { system().stopwatch.pause(); }, 74);
  } else {
    if (watch.state() == RunState::Paused) {
      ui::iconButton(controls, icons::restart, ui::ButtonLook::Secondary, [this] { system().stopwatch.reset(); }, 74);
    }
    ui::iconButton(controls, icons::play, ui::ButtonLook::Primary, [this] { system().stopwatch.start(); }, 74);
  }
  laps->setCount(watch.laps().size());
}

void StopwatchPage::update() { ui::setText(reading, formatDuration(system().stopwatch.elapsedMs(), true)); }

}  // namespace cyborg
