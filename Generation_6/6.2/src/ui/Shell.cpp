#include "Shell.h"

#include <algorithm>

#include "../core/System.h"
#include "Dialogs.h"
#include "Widgets.h"

namespace cyborg {

namespace {

constexpr int launcherCell = 118;
constexpr uint32_t toastMs = 2200;
constexpr uint32_t notificationToastMs = 4500;

const char* batteryIconFor(const BatteryReading& reading) {
  static constexpr const char* levels[] = {icons::battery0, icons::battery1, icons::battery2, icons::battery3, icons::battery4};
  if (!reading.present) return icons::plug;
  if (reading.charging) return icons::batteryCharging;
  return levels[std::min(4, (reading.percent + 12) / 25)];
}

const char* wifiIconFor(int8_t signal) { return signal > -60 ? icons::wifi : signal > -72 ? icons::wifi2 : icons::wifi1; }

bool isSwipe(lv_dir_t direction) { return lv_indev_get_gesture_dir(lv_indev_active()) == direction; }

void hideAndDelete(lv_obj_t*& object) {
  if (!object) return;
  lv_obj_add_flag(object, LV_OBJ_FLAG_HIDDEN);
  lv_obj_delete_async(object);
  object = nullptr;
}

}  // namespace

void Shell::begin() {
  buildHome();
  buildStatusBar();
  applyWatchFace();
  subscription = system.events.subscribe([this](const Event& event) { handleEvent(event); });
  lv_timer_create([](lv_timer_t* timer) { static_cast<Shell*>(lv_timer_get_user_data(timer))->updateSecond(); }, 250, this);
  lv_screen_load(homeScreen);
  updateStatusBar();
}

void Shell::handleEvent(const Event& event) {
  switch (event.type) {
    case EventType::SettingsChanged:
      applyWatchFace();
      updateStatusBar();
      break;
    case EventType::MinuteChanged:
    case EventType::TimeChanged:
    case EventType::BatteryChanged:
    case EventType::WifiChanged:
    case EventType::BluetoothChanged:
    case EventType::AlarmsChanged:
    case EventType::RecorderChanged:
      updateRecordingIndicator();
      break;
    case EventType::MediaChanged:
      updateStatusBar();
      break;
    case EventType::AlertChanged:
      showAlert();
      break;
    case EventType::NotificationsChanged:
      updateStatusBar();
      if (event.value == 1) showToastFor(event.id);
      break;
    case EventType::ScreenChanged:
      if (event.value == 1) {
        updateSecond();
        updateStatusBar();
        lv_obj_invalidate(lv_screen_active());
        lv_obj_invalidate(lv_layer_top());
      } else {
        closePanel();
      }
      break;
    default:
      break;
  }
}

// ---- Home ----

void Shell::buildHome() {
  homeScreen = lv_obj_create(nullptr);
  lv_obj_remove_style_all(homeScreen);
  lv_obj_remove_flag(homeScreen, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_color(homeScreen, color(colors::background), 0);
  lv_obj_set_style_bg_opa(homeScreen, LV_OPA_COVER, 0);
  faceHolder = ui::box(homeScreen);
  lv_obj_set_size(faceHolder, LV_PCT(100), LV_PCT(100));
  ui::on(homeScreen, LV_EVENT_GESTURE, [this](lv_event_t*) {
    if (launcher) return;
    const bool isUp = isSwipe(LV_DIR_TOP), isDown = isSwipe(LV_DIR_BOTTOM);
    if (!isUp && !isDown) return;
    // The rest of the swipe must not scroll what it has just opened.
    lv_indev_wait_release(lv_indev_active());
    isUp ? openLauncher() : toggleQuickPanel();
  });
  ui::on(homeScreen, LV_EVENT_LONG_PRESSED, [this](lv_event_t*) {
    if (launcher) return;
    lv_indev_wait_release(lv_indev_active());
    std::vector<std::string> names;
    for (int index = 0; index < watchFaceCount; ++index) names.push_back(watchFaces[index].name);
    ui::dialogs::pick("Watch face", names, system.settings.get().watchFace,
                      [this](int index) { system.settings.change([index](SystemSettings& s) { s.watchFace = static_cast<uint8_t>(index); }); });
  });
}

void Shell::applyWatchFace() {
  const int wanted = std::min<int>(system.settings.get().watchFace, watchFaceCount - 1);
  if (wanted == faceIndex) return;
  faceIndex = wanted;
  lv_obj_clean(faceHolder);
  face = watchFaces[wanted].create();
  face->build(faceHolder, system);
  face->update(system);
}

void Shell::updateSecond() {
  if (lv_screen_active() == homeScreen && !launcher && face) face->update(system);
  if (recordingPill) updateRecordingIndicator();
}

void Shell::showHome() {
  lv_screen_load(homeScreen);
  updateSecond();
  updateStatusBar();
}

void Shell::openLauncher() {
  if (launcher) return;
  buildLauncher();
  lv_obj_add_flag(faceHolder, LV_OBJ_FLAG_HIDDEN);
  ui::slideIn(launcher, 0, 80);
  updateStatusBar();
}

void Shell::closeLauncher() {
  if (!launcher) return;
  hideAndDelete(launcher);
  lv_obj_remove_flag(faceHolder, LV_OBJ_FLAG_HIDDEN);
  updateSecond();
  updateStatusBar();
}

void Shell::buildLauncher() {
  launcher = ui::scrollColumn(homeScreen);
  lv_obj_set_pos(launcher, 0, layout::statusBarHeight);
  lv_obj_set_flex_flow(launcher, LV_FLEX_FLOW_ROW_WRAP);
  ui::fit(launcher, [target = launcher] {
    lv_obj_set_size(target, layout::width, layout::height - layout::statusBarHeight);
    lv_obj_set_style_pad_hor(target, (layout::width - layout::width / launcherCell * launcherCell) / 2, 0);
  });
  lv_obj_set_style_pad_top(launcher, 14, 0);
  lv_obj_set_style_pad_row(launcher, 8, 0);
  lv_obj_set_style_pad_column(launcher, 0, 0);
  for (const AppDescriptor& descriptor : AppRegistration::all()) {
    if (descriptor.order < 0) continue;
    lv_obj_t* cell = ui::column(launcher, 6);
    lv_obj_set_size(cell, launcherCell, 122);
    lv_obj_set_flex_align(cell, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t* tile = ui::box(cell);
    lv_obj_set_size(tile, 84, 84);
    lv_obj_set_style_radius(tile, 26, 0);
    lv_obj_set_style_bg_color(tile, color(colors::surface), 0);
    lv_obj_set_style_bg_opa(tile, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(tile, 1, 0);
    lv_obj_set_style_border_color(tile, color(colors::outline), 0);
    lv_obj_center(ui::accentLabel(tile, descriptor.icon, fonts::iconLarge));
    ui::label(cell, descriptor.name, fonts::caption);
    lv_obj_set_style_opa(cell, LV_OPA_60, LV_STATE_PRESSED);
    ui::onClick(cell, [this, id = descriptor.id] { system.apps.open(id); });
  }
  // Pulling down at the top returns to the watch face.
  ui::on(launcher, LV_EVENT_SCROLL, [this](lv_event_t*) {
    if (launcher && lv_obj_get_scroll_y(launcher) < -70 && lv_indev_active()) {
      lv_indev_wait_release(lv_indev_active());
      closeLauncher();
    }
  });
}

// ---- Status bar ----

void Shell::buildStatusBar() {
  statusBar = ui::row(lv_layer_top(), 6);
  lv_obj_set_size(statusBar, LV_PCT(100), layout::statusBarHeight);
  lv_obj_set_style_pad_hor(statusBar, 58, 0);  // Clears the rounded corners.
  lv_obj_set_style_pad_top(statusBar, 6, 0);
  lv_obj_add_flag(statusBar, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_remove_flag(statusBar, LV_OBJ_FLAG_GESTURE_BUBBLE);
  lv_obj_set_ext_click_area(statusBar, 4);
  statusTime = ui::label(statusBar, "", fonts::body);
  lv_obj_t* right = ui::inlineRow(statusBar, 6);
  statusIcons = ui::label(right, "", fonts::iconSmall, colors::muted);
  lv_obj_set_style_text_letter_space(statusIcons, 6, 0);
  batteryIcon = ui::label(right, "", fonts::icon);
  ui::onClick(statusBar, [this] { toggleQuickPanel(); });
  ui::on(statusBar, LV_EVENT_GESTURE, [this](lv_event_t*) {
    if (!isSwipe(LV_DIR_BOTTOM)) return;
    lv_indev_wait_release(lv_indev_active());
    toggleQuickPanel();
  });
}

void Shell::setStatusBarVisible(bool visible) {
  lv_obj_set_flag(statusBar, LV_OBJ_FLAG_HIDDEN, !visible);
  updateStatusBar();
}

void Shell::updateStatusBar() {
  const bool onFace = lv_screen_active() == homeScreen && !launcher && !panel;
  ui::setText(statusTime, onFace ? "" : system.time.formatTime(system.time.now()));
  std::string text;
  if (!system.notifications.all().empty()) text += icons::bell;
  if (system.media.state() == PlaybackState::Playing) text += icons::music;
  if (system.settings.get().silentMode) text += icons::bellOff;
  if (system.bluetooth.isReady()) text += icons::bluetooth;
  if (system.wifi.isConnected()) text += wifiIconFor(system.wifi.linkInfo().signal);
  ui::setText(statusIcons, text);
  const BatteryReading& reading = system.power.battery();
  ui::setText(batteryIcon, batteryIconFor(reading));
  ui::setColor(batteryIcon, reading.charging ? colors::success : reading.present && reading.percent <= 15 ? colors::danger : colors::text);
}

// Shown above everything, full-screen pages included, for as long as the microphones are on.
void Shell::updateRecordingIndicator() {
  const RecorderState state = system.recorder.state();
  if (state == RecorderState::Idle) return hideAndDelete(recordingPill);
  if (!recordingPill) {
    recordingPill = ui::inlineRow(lv_layer_sys(), 6);
    lv_obj_set_size(recordingPill, LV_SIZE_CONTENT, 32);
    lv_obj_set_style_radius(recordingPill, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(recordingPill, color(colors::danger), 0);
    lv_obj_set_style_bg_opa(recordingPill, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_hor(recordingPill, 12, 0);
    lv_obj_align(recordingPill, LV_ALIGN_TOP_MID, 0, 5);
    lv_obj_set_ext_click_area(recordingPill, 8);
    ui::label(recordingPill, "", fonts::caption, 0x000000);
    ui::onClick(recordingPill, [this] {
      if (system.apps.currentId() == std::string("recorder")) return;
      ui::dialogs::closeAll();
      closePanel();
      system.apps.openOnTop("recorder");
    });
  }
  const std::string elapsed = formatDuration(system.recorder.elapsedMs());
  ui::setText(lv_obj_get_child(recordingPill, 0), (state == RecorderState::Paused ? icons::pause : icons::record) + std::string(" ") + elapsed);
  lv_obj_set_style_bg_color(recordingPill, color(state == RecorderState::Paused ? colors::warning : colors::danger), 0);
}

// ---- Quick panel and recent applications ----

void Shell::toggleQuickPanel() {
  const bool wasOpen = panel && !panelShowsRecents;
  closePanel();
  if (!wasOpen) openPanel(false);
}

void Shell::toggleRecents() {
  const bool wasOpen = panel && panelShowsRecents;
  closePanel();
  if (!wasOpen) openPanel(true);
}

void Shell::closePanel() {
  hideAndDelete(panel);
  updateStatusBar();
}

void Shell::openPanel(bool recentsOnly) {
  panelShowsRecents = recentsOnly;
  panel = ui::box(lv_layer_top());
  lv_obj_set_size(panel, LV_PCT(100), LV_PCT(100));
  lv_obj_set_style_bg_color(panel, color(colors::background), 0);
  lv_obj_set_style_bg_opa(panel, LV_OPA_COVER, 0);
  lv_obj_add_flag(panel, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_move_to_index(panel, lv_obj_get_index(statusBar));  // Below the status bar.

  lv_obj_t* list = ui::scrollColumn(panel);
  lv_obj_set_pos(list, 0, layout::statusBarHeight + 6);
  ui::fit(list, [list] { lv_obj_set_size(list, layout::width, layout::height - layout::statusBarHeight - 6 - 44); });
  lv_obj_set_style_pad_bottom(list, 16, 0);
  recentsOnly ? fillRecents(list) : fillQuickPanel(list);

  lv_obj_t* handle = ui::box(panel);
  lv_obj_set_size(handle, LV_PCT(100), 44);
  lv_obj_align(handle, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_obj_center(ui::label(handle, icons::chevronUp, fonts::icon, colors::muted));
  ui::onClick(handle, [this] { closePanel(); });
  ui::on(handle, LV_EVENT_GESTURE, [this](lv_event_t*) {
    if (isSwipe(LV_DIR_TOP)) closePanel();
  });
  ui::slideIn(list, 0, -60);
  updateStatusBar();
}

void Shell::fillRecents(lv_obj_t* list) {
  ui::sectionLabel(list, "Recent applications");
  if (system.apps.recent().empty()) ui::emptyState(list, icons::history, "Nothing yet", "Applications you open appear here.");
  for (const AppDescriptor* descriptor : system.apps.recent()) {
    ui::listRow(list, descriptor->icon, descriptor->name, "", [this, id = descriptor->id] {
      closePanel();
      if (std::string(id) != system.apps.currentId()) system.apps.open(id);
    });
  }
}

void Shell::fillQuickPanel(lv_obj_t* list) {
  const CivilTime now = system.time.now();
  ui::label(list, TimeService::formatLongDate(now), fonts::body, colors::muted);

  struct Tile {
    const char* icon;
    bool isOn;
    std::function<bool()> toggle;  // Returns the new state.
  };
  const std::vector<Tile> tiles = {
      {icons::wifi, system.wifi.isEnabled(), [this] { return system.wifi.setEnabled(!system.wifi.isEnabled()), system.wifi.isEnabled(); }},
      {icons::bluetooth, system.bluetooth.isEnabled(),
       [this] { return system.bluetooth.setEnabled(!system.bluetooth.isEnabled()), system.bluetooth.isEnabled(); }},
      {icons::bellOff, system.settings.get().silentMode,
       [this] { return system.settings.change([](SystemSettings& s) { s.silentMode = !s.silentMode; }), system.settings.get().silentMode; }},
      {icons::bolt, system.settings.get().powerSaving,
       [this] { return system.settings.change([](SystemSettings& s) { s.powerSaving = !s.powerSaving; }), system.settings.get().powerSaving; }},
      {icons::autoRotate, system.settings.get().rotationMode == RotationMode::Automatic,
       [this] {
         const bool wasAutomatic = system.settings.get().rotationMode == RotationMode::Automatic;
         system.orientation.chooseMode(wasAutomatic ? RotationMode::Locked : RotationMode::Automatic);
         toast(wasAutomatic ? "Screen locked in this position" : "Screen turns with the watch");
         return !wasAutomatic;
       }},
  };
  lv_obj_t* grid = ui::row(list, 8);
  for (const Tile& tile : tiles) {
    lv_obj_t* item = ui::iconButton(grid, tile.icon, tile.isOn ? ui::ButtonLook::Primary : ui::ButtonLook::Secondary, nullptr, 68);
    ui::onClick(item, [item, toggle = tile.toggle] { ui::setLook(item, toggle() ? ui::ButtonLook::Primary : ui::ButtonLook::Secondary); });
  }
  lv_obj_t* shortcuts = ui::row(list, 8);
  for (const auto& [icon, name, id] : {std::tuple{icons::settings, "Settings", "settings"}, std::tuple{icons::moon, "Sleep", "sleep"}}) {
    ui::grow(ui::button(shortcuts, name, ui::ButtonLook::Secondary,
                        [this, target = id] {
                          closePanel();
                          system.apps.openOnTop(target);
                        },
                        icon));
  }

  ui::SliderOptions brightness;
  brightness.lowest = 1;
  brightness.value = system.settings.get().brightness;
  brightness.suffix = "%";
  ui::sliderRow(list, icons::sun, "Brightness", brightness,
                [this](int value) { system.settings.change([value](SystemSettings& s) { s.brightness = static_cast<uint8_t>(value); }); });
  ui::SliderOptions volume;
  volume.value = system.settings.get().mediaVolume;
  volume.suffix = "%";
  ui::sliderRow(list, icons::volume, "Volume", volume,
                [this](int value) { system.settings.change([value](SystemSettings& s) { s.mediaVolume = static_cast<uint8_t>(value); }); });

  if (system.media.state() == PlaybackState::Playing || system.media.state() == PlaybackState::Paused) {
    lv_obj_t* player = ui::card(list);
    lv_obj_t* name = ui::label(player, paths::stem(system.media.path()));
    lv_obj_set_width(name, LV_PCT(100));
    lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_height(name, lv_font_get_line_height(fonts::body));
    lv_obj_t* controls = ui::row(player);
    lv_obj_set_flex_align(controls, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    ui::iconButton(controls, icons::previous, ui::ButtonLook::Secondary, [this] { system.media.previous(); });
    lv_obj_t* toggle = ui::iconButton(controls, system.media.state() == PlaybackState::Playing ? icons::pause : icons::play, ui::ButtonLook::Primary, nullptr);
    ui::onClick(toggle, [this, toggle] {
      system.media.togglePause();
      ui::setButtonText(toggle, "", system.media.state() == PlaybackState::Playing ? icons::pause : icons::play);
    });
    ui::iconButton(controls, icons::next, ui::ButtonLook::Secondary, [this] { system.media.next(); });
  }

  const auto& notifications = system.notifications.all();
  if (notifications.empty()) return;
  ui::sectionLabel(list, "Notifications");
  for (const Notification& item : notifications) {
    const std::string when = system.time.formatTime(system.time.localAt(item.timeUtc));
    ui::listRow(list, item.icon, item.title, when + (item.message.empty() ? "" : "  " + item.message), [this, id = item.id, app = item.appId] {
      closePanel();
      system.notifications.remove(id);
      if (!app.empty()) system.apps.openOnTop(app);
    });
  }
  ui::button(list, "Clear all", ui::ButtonLook::Secondary, [this] {
    system.notifications.clear();
    closePanel();
  });
}

// ---- Messages and alerts ----

void Shell::toast(const std::string& text) {
  hideAndDelete(toastBox);
  toastBox = ui::box(lv_layer_top());
  lv_obj_set_size(toastBox, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_style_bg_color(toastBox, color(colors::raised), 0);
  lv_obj_set_style_bg_opa(toastBox, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(toastBox, 26, 0);
  lv_obj_set_style_pad_hor(toastBox, 24, 0);
  lv_obj_set_style_pad_ver(toastBox, 14, 0);
  lv_obj_t* message = ui::label(toastBox, text);
  lv_obj_set_style_max_width(message, 300, 0);
  lv_label_set_long_mode(message, LV_LABEL_LONG_MODE_WRAP);
  lv_obj_set_style_text_align(message, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(toastBox, LV_ALIGN_BOTTOM_MID, 0, -60);
  ui::slideIn(toastBox, 0, 30);
  lv_obj_delete_delayed(toastBox, toastMs);
  ui::on(toastBox, LV_EVENT_DELETE, [this, object = toastBox](lv_event_t*) {
    if (toastBox == object) toastBox = nullptr;
  });
}

void Shell::showToastFor(uint32_t notificationId) {
  if (system.notifications.all().empty() || !system.power.isScreenOn()) return;
  const Notification& item = system.notifications.all().front();
  if (item.id != notificationId) return;
  lv_obj_t* holder = ui::box(lv_layer_top());
  lv_obj_set_size(holder, 382, layout::rowHeight);
  lv_obj_align(holder, LV_ALIGN_TOP_MID, 0, layout::statusBarHeight + 6);
  const ui::ListRow parts = ui::listRow(holder, item.icon, item.title, item.message, [this, holder, app = item.appId, id = item.id] {
    lv_obj_delete_async(holder);
    system.notifications.remove(id);
    if (!app.empty()) system.apps.openOnTop(app);
  });
  lv_obj_set_style_bg_color(parts.root, color(colors::raised), 0);
  ui::slideIn(holder, 0, -80);
  lv_obj_delete_delayed(holder, notificationToastMs);
}

void Shell::showAlert() {
  hideAndDelete(alertBox);
  const Alert* alert = system.notifications.currentAlert();
  if (!alert) return;
  alertBox = ui::column(lv_layer_sys(), 14);
  lv_obj_set_size(alertBox, LV_PCT(100), LV_PCT(100));
  lv_obj_set_style_bg_color(alertBox, color(colors::background), 0);
  lv_obj_set_style_bg_opa(alertBox, LV_OPA_COVER, 0);
  lv_obj_add_flag(alertBox, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_flex_align(alertBox, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  const char* icon = alert->kind == AlertKind::Alarm ? icons::alarm : alert->kind == AlertKind::Timer ? icons::hourglass : icons::calendar;
  ui::accentLabel(alertBox, icon, fonts::iconLarge);
  lv_obj_t* heading = ui::paragraph(alertBox, alert->title, fonts::title, colors::text);
  lv_obj_set_width(heading, 320);
  lv_obj_set_style_text_align(heading, LV_TEXT_ALIGN_CENTER, 0);
  if (alert->kind == AlertKind::Alarm) {
    ui::label(alertBox, alert->message, fonts::numberLarge);
  } else {
    ui::label(alertBox, alert->message, fonts::body, colors::muted);
  }
  // Below each other, or side by side when the screen is wide.
  lv_obj_t* answers = ui::box(alertBox);
  lv_obj_set_size(answers, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_style_pad_gap(answers, 14, 0);
  lv_obj_set_style_margin_top(answers, 16, 0);
  lv_obj_t* dismiss = ui::button(answers, "Dismiss", ui::ButtonLook::Primary, [this] { system.notifications.answer(AlertOutcome::Dismissed); });
  ui::fit(answers, [answers] {
    lv_obj_set_flex_flow(answers, layout::isLandscape() ? LV_FLEX_FLOW_ROW : LV_FLEX_FLOW_COLUMN);
    for (uint32_t index = 0; index < lv_obj_get_child_count(answers); ++index) lv_obj_set_size(lv_obj_get_child(answers, index), layout::isLandscape() ? 215 : 290, 80);
  });
  lv_obj_set_size(dismiss, layout::isLandscape() ? 215 : 290, 80);
  if (!alert->canSnooze) return;
  lv_obj_t* snooze = ui::button(answers, "Snooze " + std::to_string(snoozeMinutes) + " min", ui::ButtonLook::Secondary,
                                [this] { system.notifications.answer(AlertOutcome::Snoozed); }, icons::snooze);
  lv_obj_set_size(snooze, layout::isLandscape() ? 215 : 290, 80);
}

bool Shell::closeOverlay() {
  if (ui::dialogs::closeTop()) return true;
  if (panel) {
    closePanel();
    return true;
  }
  if (launcher && system.apps.isHome()) {
    closeLauncher();
    return true;
  }
  return false;
}

bool Shell::isAnythingOnTop() const {
  for (lv_obj_t* layer : {lv_layer_top(), lv_layer_sys()}) {
    for (uint32_t index = 0; index < lv_obj_get_child_count(layer); ++index) {
      if (!lv_obj_has_flag(lv_obj_get_child(layer, static_cast<int32_t>(index)), LV_OBJ_FLAG_HIDDEN)) return true;
    }
  }
  return false;
}

void Shell::closeAllOverlays() {
  ui::dialogs::closeAll();
  closePanel();
  closeLauncher();
}

}  // namespace cyborg
