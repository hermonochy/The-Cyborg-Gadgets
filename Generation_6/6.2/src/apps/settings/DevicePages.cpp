#include <algorithm>
#include <cmath>

#include "../../AppKit.h"
#include "../../config/Version.h"
#include "../../hardware/SystemInfo.h"
#include "../../services/BuiltInFiles.h"
#include "SettingsPages.h"

namespace cyborg {

namespace {

constexpr int deepSleepChoices[] = {0, 15, 30, 60, 240};
constexpr int levelSize = 180;

const std::vector<std::string> buttonActions = {"Nothing", "Back", "Home", "Screen on or off", "Launcher", "Recent applications", "Quick settings",
                                                "Play or pause", "Louder", "Quieter", "Stopwatch", "Sleep menu"};

std::string usage(const MemoryUsage& memory) {
  return formatBytes(memory.free) + " free of " + formatBytes(memory.total) + ", lowest " + formatBytes(memory.lowestFree);
}

const char* describe(ChargePhase phase) {
  switch (phase) {
    case ChargePhase::Precharge:
      return "Preparing an empty battery";
    case ChargePhase::ConstantCurrent:
      return "Charging fast";
    case ChargePhase::ConstantVoltage:
      return "Nearly full";
    case ChargePhase::Full:
      return "Full";
    case ChargePhase::NotCharging:
      break;
  }
  return "Not charging";
}

}  // namespace

// ---- Motion ----

void MotionPage::build() {
  addList();
  if (!system().motion.isAvailable()) {
    ui::emptyState(list, icons::warning, "No motion sensor", "The QMI8658 did not answer.");
    return;
  }
  addChoice(icons::watch, "Wake the screen", {"Never", "When I raise my wrist", "On any movement"}, static_cast<int>(settings().motionWake),
            [](SystemSettings& s, int index) { s.motionWake = static_cast<MotionWake>(index); });
  ui::SliderOptions threshold;
  threshold.lowest = 40;
  threshold.highest = 250;
  threshold.value = settings().motionThresholdMg;
  threshold.suffix = " mg";
  addSlider(icons::tune, "Movement needed", threshold, [](SystemSettings& s, int value) { s.motionThresholdMg = static_cast<uint8_t>(value); });
  ui::paragraph(list, "Lower values wake more easily and use more battery.", fonts::caption);

  ui::sectionLabel(list, "Live readings");
  lv_obj_t* holder = ui::box(list);
  lv_obj_set_size(holder, LV_PCT(100), levelSize + 12);
  level = ui::box(holder);
  lv_obj_set_size(level, levelSize, levelSize);
  lv_obj_center(level);
  ui::on(level, LV_EVENT_DRAW_MAIN, [this](lv_event_t* event) {
    lv_area_t area;
    lv_obj_get_coords(level, &area);
    lv_draw_rect_dsc_t shape;
    lv_draw_rect_dsc_init(&shape);
    shape.radius = LV_RADIUS_CIRCLE;
    shape.bg_opa = LV_OPA_TRANSP;
    shape.border_width = 2;
    shape.border_color = color(colors::outline);
    lv_draw_rect(lv_event_get_layer(event), &shape, &area);
    const Vector3 pull = system().motion.latest().acceleration;
    const auto place = [](float g) { return static_cast<int>(std::clamp(g, -1.0f, 1.0f) * (levelSize / 2 - 14)); };
    // Like the bubble of a spirit level, it moves towards the higher side.
    const int x = area.x1 + levelSize / 2 + place(pull.y), y = area.y1 + levelSize / 2 - place(pull.x);
    shape.border_width = 0;
    shape.bg_opa = LV_OPA_COVER;
    shape.bg_color = Theme::instance().accent();
    const lv_area_t bubble = {x - 13, y - 13, x + 13, y + 13};
    lv_draw_rect(lv_event_get_layer(event), &shape, &bubble);
  });
  readings = ui::paragraph(list, "", fonts::monoSmall, colors::text);
  every(60, [this] {
    const MotionSample sample = system().motion.latest();
    const Orientation tilt = orientationFrom(sample.acceleration);
    char text[200];
    snprintf(text, sizeof(text), "g    x %+6.2f  y %+6.2f  z %+6.2f\n°/s  x %+6.0f  y %+6.0f  z %+6.0f\ntilt  pitch %+4.0f°  roll %+4.0f°", sample.acceleration.x,
             sample.acceleration.y, sample.acceleration.z, sample.rotation.x, sample.rotation.y, sample.rotation.z, tilt.pitch, tilt.roll);
    ui::setText(readings, text);
    lv_obj_invalidate(level);
  });
  ui::listRow(list, icons::crosshair, "Calibrate", "Lay the watch flat, face up", [this] { calibrate(); });
  ui::listRow(list, icons::undo, "Remove calibration", "", [this] {
    system().motion.clearCalibration();
    system().shell.toast("Calibration removed");
  });
}

void MotionPage::onShow() {
  if (system().motion.isAvailable()) stream = system().motion.stream();
}

void MotionPage::onHide() { stream.reset(); }

void MotionPage::calibrate() {
  if (isCalibrating) return;
  isCalibrating = true;
  system().shell.toast("Keep it still...");
  const auto succeeded = std::make_shared<bool>(false);
  MotionService& motion = system().motion;
  inBackground(system().workJobs, [&motion, succeeded] { *succeeded = motion.calibrate(); }, [this, succeeded] {
    isCalibrating = false;
    system().shell.toast(*succeeded ? "Calibrated" : "It moved. Please try again.");
  });
}

// ---- Power ----

void PowerPage::build() {
  addList();
  addRow(icons::battery3, "Battery", [this]() -> std::string {
    const BatteryReading& battery = system().power.battery();
    if (!battery.available) return "The power chip does not answer";
    if (!battery.present) return "No battery connected";
    char text[64];
    snprintf(text, sizeof(text), "%u%%, %u.%02u V", battery.percent, battery.millivolts / 1000u, battery.millivolts % 1000u / 10u);
    return text;
  });
  addRow(icons::plug, "Charging", [this]() -> std::string {
    const BatteryReading& battery = system().power.battery();
    return std::string(describe(battery.phase)) + (battery.usbPower ? ", USB connected" : "");
  });
  addToggle(icons::bolt, "Power saving", settings().powerSaving, [](SystemSettings& s, int on) { s.powerSaving = on; });
  ui::paragraph(list, "Dims the screen, switches it off sooner and slows the processor.", fonts::caption);
  addToggle(icons::moon, "Light sleep", settings().lightSleepEnabled, [](SystemSettings& s, int on) { s.lightSleepEnabled = on; });
  std::vector<std::string> names;
  int selected = 0;
  for (const int minutes : deepSleepChoices) {
    if (minutes == settings().deepSleepMinutes) selected = static_cast<int>(names.size());
    names.push_back(minutes == 0 ? "Never" : minutes < 60 ? "After " + std::to_string(minutes) + " minutes" : "After " + std::to_string(minutes / 60) + (minutes == 60 ? " hour" : " hours"));
  }
  addChoice(icons::sleep, "Deep sleep by itself", names, selected, [](SystemSettings& s, int index) { s.deepSleepMinutes = static_cast<uint16_t>(deepSleepChoices[index]); });
  addToggle(icons::plug, "Stay awake on USB", settings().stayAwakeOnUsb, [](SystemSettings& s, int on) { s.stayAwakeOnUsb = on; });
  ui::listRow(list, icons::power, "Sleep and switch off", "", [this] { system().apps.openOnTop("sleep"); });
}

void PowerPage::onEvent(const Event& event) {
  if (event.type == EventType::BatteryChanged) refreshDetails();
}

// ---- Buttons ----

void ButtonsPage::build() {
  addList();
  const auto add = [this](const char* caption, ButtonAction SystemSettings::*setting) {
    addChoice(icons::watch, caption, buttonActions, static_cast<int>(settings().*setting),
              [setting](SystemSettings& s, int index) { s.*setting = static_cast<ButtonAction>(index); });
  };
  ui::sectionLabel(list, "BOOT");
  add("Press", &SystemSettings::bootShort);
  add("Press twice", &SystemSettings::bootDouble);
  add("Hold", &SystemSettings::bootLong);
  ui::sectionLabel(list, "PWR");
  add("Press", &SystemSettings::powerShort);
  add("Press twice", &SystemSettings::powerDouble);
  add("Hold", &SystemSettings::powerLong);
  ui::paragraph(list, "Holding PWR for about six seconds always cuts the power. The power chip does that by itself.", fonts::caption);
}

// ---- Storage ----

void StoragePage::build() { addList(); }
void StoragePage::onShow() { rebuild(); }
void StoragePage::onEvent(const Event& event) {
  if (event.type == EventType::StorageChanged) rebuild();
}

void StoragePage::rebuild() {
  lv_obj_clean(list);
  if (!system().files.isCardAvailable()) {
    ui::listRow(list, icons::sdCard, "SD card", "None found. Tap to look again.", [this] {
      FileService& files = system().files;
      inBackground(system().fileJobs, [&files] { files.pollCard(); }, [this] { rebuild(); });
    });
  }
  for (const StorageVolume& volume : system().files.volumes()) {
    lv_obj_t* card = ui::card(list);
    lv_obj_t* heading = ui::row(card);
    ui::label(heading, volume.name);
    lv_obj_t* text = ui::label(heading, "", fonts::caption, colors::muted);
    lv_obj_t* bar = lv_bar_create(card);
    lv_obj_remove_style_all(bar);
    lv_obj_set_size(bar, LV_PCT(100), 10);
    lv_obj_set_style_radius(bar, 5, 0);
    lv_obj_set_style_bg_color(bar, color(colors::outline), 0);
    lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(bar, 5, LV_PART_INDICATOR);
    lv_obj_add_style(bar, Theme::instance().accentFill(), LV_PART_INDICATOR);
    // Counting the free space of a large card takes a while.
    const auto space = std::make_shared<VolumeSpace>();
    FileService& files = system().files;
    const auto isCurrent = std::make_shared<bool>(true);
    ui::on(card, LV_EVENT_DELETE, [isCurrent](lv_event_t*) { *isCurrent = false; });
    inBackground(system().fileJobs, [&files, space, root = volume.root] { *space = files.spaceOf(root); }, [space, text, bar, isCurrent] {
      if (!*isCurrent || space->totalBytes == 0) return;
      ui::setText(text, describeSpace(*space));
      lv_bar_set_value(bar, static_cast<int32_t>(space->usedBytes * 100 / space->totalBytes), LV_ANIM_OFF);
    });
    if (volume.isRemovable) {
      ui::listRow(list, icons::sdCard, "Remove safely", system().sdCard.typeName(), [this] {
        FileService& files = system().files;
        inBackground(system().fileJobs, [&files] { files.unmountCard(); }, [this] {
          system().shell.toast("You can take the card out");
          rebuild();
        });
      });
    }
    ui::listRow(list, icons::trash, volume.isRemovable ? "Erase the card" : "Erase internal files", "Deletes every file", [this, root = volume.root, name = std::string(volume.name)] {
      confirmErase(root, name);
    });
  }
  ui::listRow(list, icons::restart, "Game data and examples", "Bring back what is missing", [this] {
    const auto written = std::make_shared<int>(0);
    FileService& files = system().files;
    inBackground(system().fileJobs, [&files, written] { *written = restoreBuiltInFiles(files); }, [this, written] {
      system().shell.toast(*written < 0 ? "Internal storage cannot be written" : *written == 0 ? "Nothing is missing" : counted(static_cast<size_t>(*written), "file is", "files are") + " back");
      rebuild();
    });
  });
}

void StoragePage::confirmErase(const std::string& root, const std::string& volumeName) {
  ui::dialogs::confirm("Erase " + volumeName + "?", "Every file and folder on it is deleted.", "Continue", true, [this, root, volumeName] {
    ui::dialogs::confirm("Are you sure?", "This cannot be undone.", "Erase " + volumeName, true, [this, root] {
      system().media.stop();
      const auto progress = std::make_shared<FileProgress>();
      const auto error = std::make_shared<FileError>(FileError::None);
      const auto dialog = std::make_shared<ui::dialogs::Progress>("Erasing", [progress] { progress->cancelled = true; });
      FileService& files = system().files;
      inBackground(system().fileJobs, [&files, root, progress, error] { *error = files.eraseVolume(root, *progress); }, [this, dialog, error] {
        dialog->close();
        system().shell.toast(*error == FileError::None ? "Erased" : describe(*error));
        rebuild();
      });
    });
  });
}

// ---- About ----

void AboutPage::build() {
  addList();
  addRow(icons::info, firmwareName, [] { return std::string("Version ") + firmwareVersion; });
  addRow(icons::watch, "Board", [] { return std::string(hardwareName); });
  addRow(icons::cpu, "Processor", [] { return systeminfo::chipDescription() + ", now " + std::to_string(systeminfo::cpuMegahertz()) + " MHz"; });
  addRow(icons::link, "Framework", [] { return systeminfo::frameworkVersion(); });
  addRow(icons::crosshair, "Touch controller", [this] { return std::string(system().touch.controllerName()); });
  addRow(icons::clock, "Running for", [] { return formatDuration(uptimeMs()); });
  addRow(icons::restart, "Last start", [] { return std::string(systeminfo::resetReason()); });
  if (!system().lastCrash().empty()) {
    ui::listRow(list, icons::warning, "Crash report", "From before the last start", [this] { ui::dialogs::message("Crash report", system().lastCrash()); });
  }
  addRow(icons::database, "Internal RAM", [] { return usage(systeminfo::internalMemory()); });
  addRow(icons::database, "PSRAM", [] { return usage(systeminfo::largeMemory()); });
  addRow(icons::grid, "Interface memory", [] {
    lv_mem_monitor_t monitor;
    lv_mem_monitor(&monitor);
    return formatBytes(monitor.free_size) + " free of " + formatBytes(monitor.total_size);
  });
  addRow(icons::file, "Firmware", [] {
    return formatBytes(systeminfo::firmwareBytes()) + " of " + formatBytes(systeminfo::firmwareSlotBytes()) + ", flash " + formatBytes(systeminfo::flashBytes());
  });
  addRow(icons::world, "Time zone data", [] { return std::string(timeZoneDatabaseVersion); });
  ui::listRow(list, icons::activity, "Running tasks", "Processor use and stacks", [this] { app().show<TasksPage>(); });
  every(1000, [this] { refreshDetails(); });
}

void TasksPage::build() {
  addList();
  every(2000, [this] { update(); });
  update();
}

void TasksPage::update() {
  const int position = lv_obj_get_scroll_y(list);
  std::vector<TaskUsage> tasks = systeminfo::tasks();
  std::sort(tasks.begin(), tasks.end(), [](const TaskUsage& a, const TaskUsage& b) { return a.cpuPercent != b.cpuPercent ? a.cpuPercent > b.cpuPercent : a.name < b.name; });
  lv_obj_clean(list);
  for (const TaskUsage& task : tasks) {
    const std::string detail = "Core " + std::string(task.core > 1 ? "any" : std::to_string(task.core)) + ", level " + std::to_string(task.priority) + ", " +
                               formatBytes(task.freeStackBytes) + " spare";
    ui::listRow(list, icons::cpu, task.name, detail, nullptr, std::to_string(task.cpuPercent) + "%");
  }
  lv_obj_update_layout(list);
  lv_obj_scroll_to_y(list, position, LV_ANIM_OFF);
}

// ---- Restart and reset ----

void ResetPage::build() {
  addList();
  ui::listRow(list, icons::restart, "Restart", "Nothing is lost", [this] { system().power.restart(); });
  ui::listRow(list, icons::settings, "Reset settings", "Files, alarms and events stay", [this] {
    ui::dialogs::confirm("Reset settings?", "Display, sound, time, button and power settings return to their defaults.", "Reset", true, [this] {
      system().settings.reset();
      system().shell.toast("Settings reset");
      system().apps.home();
    });
  });
  ui::listRow(list, icons::sdCard, "Erase the SD card", "In Storage", [this] { app().show<StoragePage>(); });
  ui::listRow(list, icons::warning, "Factory reset", "Erases this watch", [this] {
    ui::dialogs::confirm("Factory reset?",
                         "Settings, saved networks, alarms, events, application data and the files in internal storage are erased. The SD card is not touched.",
                         "Continue", true, [this] {
                           if (!system().files.isCardAvailable()) {
                             ui::dialogs::confirm("Are you sure?", "This cannot be undone.", "Reset the watch", true, [this] { system().factoryReset(false); });
                             return;
                           }
                           ui::dialogs::choose("And the SD card?", {{icons::sdCard, "Keep its files", [this] { system().factoryReset(false); }},
                                                                    {icons::trash, "Erase it as well", [this] {
                                                                       ui::dialogs::confirm("Erase the SD card?", "Every file on the card is deleted. This cannot be undone.",
                                                                                            "Erase both", true, [this] { system().factoryReset(true); });
                                                                     }, true}});
                         });
  });
}

}  // namespace cyborg
