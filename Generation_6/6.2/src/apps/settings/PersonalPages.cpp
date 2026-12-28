#include <algorithm>

#include "../../AppKit.h"
#include "../../ui/WatchFace.h"
#include "SettingsPages.h"

namespace cyborg {

namespace {

constexpr int timeouts[] = {10, 20, 30, 60, 120, 300};
constexpr const char* recordingFolder = "Recordings";

int indexOf(const int* values, int count, int value) {
  const int* found = std::find(values, values + count, value);
  return found == values + count ? -1 : static_cast<int>(found - values);
}

}  // namespace

// ---- Display ----

void DisplayPage::build() {
  addList();
  ui::SliderOptions brightness;
  brightness.lowest = 1;
  brightness.value = settings().brightness;
  brightness.suffix = "%";
  addSlider(icons::sun, "Brightness", brightness, [](SystemSettings& s, int value) { s.brightness = static_cast<uint8_t>(value); });
  addChoice(icons::clock, "Screen off after", {"10 seconds", "20 seconds", "30 seconds", "1 minute", "2 minutes", "5 minutes"},
            indexOf(timeouts, std::size(timeouts), settings().screenTimeoutSeconds),
            [](SystemSettings& s, int index) { s.screenTimeoutSeconds = static_cast<uint16_t>(timeouts[index]); });

  lv_obj_t* card = ui::card(list);
  ui::label(card, "Accent colour");
  lv_obj_t* swatches = ui::row(card, 4);
  for (int index = 0; index < accentColorCount; ++index) {
    lv_obj_t* swatch = ui::box(swatches);
    lv_obj_set_size(swatch, 44, 44);
    lv_obj_set_style_radius(swatch, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(swatch, color(accentColors[index].color), 0);
    lv_obj_set_style_bg_opa(swatch, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(swatch, color(colors::text), 0);
    lv_obj_set_style_border_width(swatch, index == settings().accent ? 4 : 0, 0);
    lv_obj_set_ext_click_area(swatch, 4);
    ui::onClick(swatch, [this, swatches, swatch, index] {
      for (uint32_t other = 0; other < lv_obj_get_child_count(swatches); ++other) {
        lv_obj_set_style_border_width(lv_obj_get_child(swatches, static_cast<int32_t>(other)), 0, 0);
      }
      lv_obj_set_style_border_width(swatch, 4, 0);
      system().settings.change([index](SystemSettings& s) { s.accent = static_cast<uint8_t>(index); });
    });
  }
  std::vector<std::string> faces;
  for (int index = 0; index < watchFaceCount; ++index) faces.push_back(watchFaces[index].name);
  addChoice(icons::watch, "Watch face", faces, std::min<int>(settings().watchFace, watchFaceCount - 1),
            [](SystemSettings& s, int index) { s.watchFace = static_cast<uint8_t>(index); });
  addChoice(icons::activity, "Animations", {"Off", "Reduced", "Full"}, static_cast<int>(settings().animations),
            [](SystemSettings& s, int index) { s.animations = static_cast<AnimationLevel>(index); });
  addToggle(icons::crosshair, "Touch to wake", settings().touchToWake, [](SystemSettings& s, int on) { s.touchToWake = on; });
}

// ---- Sound ----

void SoundPage::build() {
  recorder = std::make_unique<WavRecorder>(system().files, system().audio);
  addList();
  ui::SliderOptions volume;
  volume.suffix = "%";
  volume.value = settings().mediaVolume;
  addSlider(icons::volume, "Media", volume, [](SystemSettings& s, int value) { s.mediaVolume = static_cast<uint8_t>(value); });
  volume.value = settings().alarmVolume;
  addSlider(icons::alarm, "Alarms", volume, [](SystemSettings& s, int value) { s.alarmVolume = static_cast<uint8_t>(value); });
  addToggle(icons::bellOff, "Silent mode", settings().silentMode, [](SystemSettings& s, int on) { s.silentMode = on; });
  ui::paragraph(list, "Silent mode mutes taps and notifications. Alarms, timers and media are still heard.", fonts::caption);
  addToggle(icons::bell, "Interface sounds", settings().interfaceSounds, [](SystemSettings& s, int on) { s.interfaceSounds = on; });
  addToggle(icons::vibrate, "Vibration", settings().hapticFeedback, [](SystemSettings& s, int on) { s.hapticFeedback = on; });
  ui::listRow(list, icons::music, "Test the speaker", "Plays a short tone", [this] { system().audio.playTone(880, 400); });

  ui::sectionLabel(list, "Microphone");
  recordRow = ui::listRow(list, icons::microphone, "Record", " ", [this] { toggleRecording(); }, " ");
  meter = lv_bar_create(list);
  lv_obj_remove_style_all(meter);
  lv_obj_set_size(meter, LV_PCT(100), 10);
  lv_obj_set_style_radius(meter, 5, 0);
  lv_obj_set_style_bg_color(meter, color(colors::raised), 0);
  lv_obj_set_style_bg_opa(meter, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(meter, 5, LV_PART_INDICATOR);
  lv_obj_add_style(meter, Theme::instance().accentFill(), LV_PART_INDICATOR);
  every(80, [this] { update(); });
  update();
}

void SoundPage::toggleRecording() {
  if (recorder->isRecording()) {
    recorder->stop();
    awake.release();
    system().shell.toast("Saved as " + paths::name(lastRecording));
    update();
    return;
  }
  const std::string folder = paths::join(system().files.defaultFolder(), recordingFolder);
  if (!system().files.exists(folder)) system().files.createFolder(paths::parent(folder), recordingFolder);
  const CivilTime now = system().time.now();
  char name[48];
  snprintf(name, sizeof(name), "Recording %04d-%02d-%02d %02d.%02d.%02d.wav", now.year, now.month, now.day, now.hour, now.minute, now.second);
  lastRecording = paths::join(folder, name);
  if (recorder->start(lastRecording)) {
    awake = system().power.keepAwake(AwakeLock::Screen);
  } else {
    system().shell.toast("The microphone or the storage is not available");
  }
  update();
}

void SoundPage::update() {
  const bool isRecording = recorder->isRecording();
  ui::setText(recordRow.icon, isRecording ? icons::stop : icons::microphone);
  ui::setText(recordRow.title, isRecording ? "Stop recording" : "Record");
  ui::setDetail(recordRow, isRecording ? formatDuration(recorder->recordedMs()) : "To the " + std::string(recordingFolder) + " folder, as WAV");
  lv_bar_set_value(meter, isRecording ? recorder->level() : 0, LV_ANIM_OFF);
}

void SoundPage::onHide() {
  if (recorder->isRecording()) toggleRecording();
}

// ---- Date and time ----

void DateTimePage::build() {
  addList();
  addToggle(icons::sync, "Set automatically", settings().automaticTime, [](SystemSettings& s, int on) { s.automaticTime = on; });
  addRow(icons::refresh, "Synchronise now", [this]() -> std::string {
    switch (system().time.syncState()) {
      case TimeSyncState::Running:
        return "Asking the time servers...";
      case TimeSyncState::Failed:
        return "No time server answered";
      case TimeSyncState::Succeeded:
        return "Last at " + system().time.formatTime(system().time.localAt(system().time.lastSyncUtc()));
      default:
        return system().wifi.isConnected() ? "Not synchronised yet" : "Needs Wi-Fi";
    }
  }, [this] {
    system().wifi.isConnected() ? system().time.startNetworkSync() : system().shell.toast("Connect to Wi-Fi first");
  });

  struct City {
    std::string name;
    std::string id;
  };
  std::vector<City> cities;
  for (size_t index = 0; index < timeZoneCount; ++index) cities.push_back({timeZoneTable[index].city, timeZoneTable[index].id});
  std::sort(cities.begin(), cities.end(), [](const City& a, const City& b) { return a.name < b.name; });
  std::vector<std::string> names, ids;
  int selected = -1;
  for (const City& city : cities) {
    if (city.id == settings().timeZone) selected = static_cast<int>(names.size());
    names.push_back(city.name);
    ids.push_back(city.id);
  }
  addChoice(icons::world, "Time zone", names, selected, [ids](SystemSettings& s, int index) { s.timeZone = ids[index]; });
  addToggle(icons::clock, "24-hour clock", settings().use24Hour, [](SystemSettings& s, int on) { s.use24Hour = on; });
  addChoice(icons::calendar, "Date format", {"Day, month, year", "Month, day, year", "Year, month, day"}, static_cast<int>(settings().dateFormat),
            [](SystemSettings& s, int index) { s.dateFormat = static_cast<DateFormat>(index); });
  ui::paragraph(list, "To set the clock by hand, open Time, then Clock.", fonts::caption);
}

void DateTimePage::onEvent(const Event& event) {
  if (event.type == EventType::TimeChanged || event.type == EventType::WifiChanged) refreshDetails();
}

}  // namespace cyborg
