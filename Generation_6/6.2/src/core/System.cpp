#include "System.h"

#include <algorithm>
#include <cstring>

#include "../config/Version.h"
#include "../games/framework/GameRecords.h"
#include "../hardware/SystemInfo.h"
#include "../scripting/ScriptService.h"
#include "../services/BuiltInFiles.h"
#include "../ui/Clipboard.h"
#include "../ui/Widgets.h"
#include "InternalStack.h"
#include "Log.h"
#include "Memory.h"

namespace cyborg {

namespace {

constexpr TaskConfig fileTask{"files", 12288, 2, Core::System, true};
constexpr TaskConfig workTask{"work", 16384, 1, Core::System, true};
constexpr TaskConfig deepTask{"deep", 98304, 1, Core::System, true};
constexpr TaskConfig radioTask{"radio", 7168, 3, Core::System};
constexpr int linesPerBuffer = 30;  // Even, because the panel only accepts even rows.
constexpr uint32_t cardCheckMs = 4000;
constexpr uint32_t longestIdleWaitMs = 500;
constexpr uint32_t screenOffWaitMs = 1000;

}  // namespace

System& System::instance() {
  static System system;
  return system;
}

System::System()
    : fileJobs(loop, fileTask),
      workJobs(loop, workTask),
      deepJobs(loop, deepTask),
      radioJobs(loop, radioTask),
      power({events, scheduler, fileJobs, workJobs, radioJobs, settings, time, files, audio, alarms, notifications, wifi, bluetooth, motion, display, touch,
             buttons, powerChip}),
      scripts(std::make_unique<ScriptService>(*this)) {}

void System::begin() {
  sleepcontrol::releaseHeldPins();
  i2c.begin();
  realTimeClock.begin();
  PowerService::resumeDeepSleepIfEarly(realTimeClock);
  logInfo("system", "%s %s, last reset: %s", firmwareName, firmwareVersion, systeminfo::resetReason());

  systeminfo::seedRandom();
  systeminfo::keepInternalMemoryFree();
  internalstack::begin();
  settings.begin();
  lock.begin();
  crashReport = systeminfo::takeCrashReport();
  if (!crashReport.empty()) logError("system", "the last session ended in a crash\n%s", crashReport.c_str());
  fileJobs.begin();
  workJobs.begin();
  radioJobs.begin();

  display.begin();
  touch.begin([this] { loop.wakeFromInterrupt(); });
  beginGraphics();
  powerChip.begin();
  vibrator.begin();
  audioCodec.begin();
  files.begin();
  fileJobs.submit([this] { installBuiltInFiles(files, store); });

  time.begin();
  audio.begin();
  notifications.begin();
  power.begin();
  const sleepcontrol::RetainedState retained = power.retainedAtStart();
  alarms.begin(retained.magic == sleepcontrol::retainedMagic ? retained.alarmsHandledUntilUtc : 0);
  timer.begin();
  stopwatch.begin();
  calendar.begin();
  motion.begin();
  lookup.begin();
  wifi.begin();
  bluetooth.begin();
  web.begin();
  mail.begin();
  downloads.whenDone = [this](const DownloadService::Item& item) {
    const std::string name = paths::name(item.path);
    shell.toast(item.state == DownloadService::State::Done ? "Saved " + name : name + ": " + item.problem);
  };
  media.begin();
  recorder.begin();
  scripts->begin();

  buttons.begin([this](ButtonId id, ButtonGesture gesture) { loop.post([this, id, gesture] { pressButton(id, gesture); }); },
                [this] {
                  loop.post([this] {
                    if (power.isScreenOn()) {
                      power.noteActivity();
                    } else {
                      buttons.swallowCurrentPress();
                      power.turnScreenOn();
                    }
                  });
                });
  subscription = events.subscribe([this](const Event& event) {
    if (event.type == EventType::SettingsChanged) Theme::instance().update(settings.get().accent, settings.get().animations);
  });
  power.onShutdown([this] {
    media.stop();
    video.close();
    recorder.finishNow();
    apps.saveSession();
  });
  power.afterScreenOff = [this] { lock.noteScreenOff(); };
  power.beforeScreenOn = [this] {
    lock.lockIfDue();
    shell.drawLockNow();
  };
  apps.begin();
  shell.begin();
  orientation.begin([this](ScreenOrientation turned) { turnScreen(turned); });
  if (retained.magic == sleepcontrol::retainedMagic) apps.restoreSession();
  logInfo("system", "ready after %u ms, %u KB internal and %u KB PSRAM free", static_cast<unsigned>(uptimeMs()),
          static_cast<unsigned>(systeminfo::internalMemory().free / 1024), static_cast<unsigned>(systeminfo::largeMemory().free / 1024));
}

void System::beginGraphics() {
  lv_init();
  lv_tick_set_cb(uptimeMs);
  lv_log_register_print_cb([](lv_log_level_t, const char* text) {
    if (std::strstr(text, "glyph dsc. not found")) return;  // Usual for foreign writing, and a line for each letter takes long.
    logWarning("lvgl", "%s", text);
  });

  const size_t bytes = board::screenWidth * linesPerBuffer * sizeof(uint16_t);
  static HeapArray<uint8_t> first = allocateFast<uint8_t>(bytes), second = allocateFast<uint8_t>(bytes);
  lv_display_t* output = lv_display_create(board::screenWidth, board::screenHeight);
  lv_display_set_buffers(output, first.get(), second.get(), bytes, LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_display_set_user_data(output, &display);
  lv_display_set_flush_cb(output, [](lv_display_t* source, const lv_area_t* area, uint8_t* pixels) {
    static_cast<Display*>(lv_display_get_user_data(source))
        ->startFlush({area->x1, area->y1, lv_area_get_width(area), lv_area_get_height(area)}, reinterpret_cast<uint16_t*>(pixels),
                     static_cast<ScreenOrientation>(lv_display_get_rotation(source)));
  });
  lv_display_set_flush_wait_cb(output, [](lv_display_t* source) { static_cast<Display*>(lv_display_get_user_data(source))->waitForFlush(); });
  // The CO5300 only accepts areas that start on even and end on odd coordinates.
  lv_display_add_event_cb(
      output,
      [](lv_event_t* event) {
        auto* area = static_cast<lv_area_t*>(lv_event_get_param(event));
        area->x1 &= ~1;
        area->y1 &= ~1;
        area->x2 |= 1;
        area->y2 |= 1;
      },
      LV_EVENT_INVALIDATE_AREA, nullptr);

  lv_indev_t* input = lv_indev_create();
  lv_indev_set_type(input, LV_INDEV_TYPE_POINTER);
  lv_indev_set_user_data(input, this);
  lv_indev_set_long_press_time(input, 450);
  lv_indev_set_scroll_limit(input, 12);
  lv_indev_set_read_cb(input, [](lv_indev_t* source, lv_indev_data_t* data) {
    auto* system = static_cast<System*>(lv_indev_get_user_data(source));
    static TouchPoint lastPoint;
    TouchPoint point;
    const bool pressed = system->touch.read(point);
    if (pressed) {
      lastPoint = point;
      system->power.noteActivity();
    }
    data->point.x = lastPoint.x;
    data->point.y = lastPoint.y;
    data->state = pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
  });
  Theme::instance().begin(settings.get().accent, settings.get().animations);
}

void System::turnScreen(ScreenOrientation orientation) {
  layout::setSize(isLandscape(orientation));
  lv_display_set_rotation(lv_display_get_default(), static_cast<lv_display_rotation_t>(orientation));
  ui::applyFits();
}

void System::runOnce(uint32_t longestWaitMs) {
  loop.drain();
  scheduler.run(time.nowUtcMs());
  power.run();
  scripts->supervise();
  settings.saveIfDue();
  checkCard();

  uint32_t waitMs = screenOffWaitMs;
  if (power.isScreenOn()) {
    waitMs = std::min<uint32_t>(lv_timer_handler(), longestIdleWaitMs);
  } else {
    // LVGL is not running, so a tap has to be noticed here.
    TouchPoint point;
    if (settings.get().touchToWake && touch.read(point)) {
      power.turnScreenOn();
      lv_indev_wait_release(lv_indev_get_next(nullptr));
      waitMs = 0;
    }
  }
  const int64_t now = time.nowUtcMs(), deadline = scheduler.nextDeadline(now);
  if (deadline != noDeadline) waitMs = static_cast<uint32_t>(std::clamp<int64_t>(deadline - now, 0, waitMs));
  loop.wait(std::min(waitMs, longestWaitMs));
}

void System::run() {
  // If the interface ever stops for good, a restart with a crash report beats a frozen watch.
  systeminfo::watchThisTask();
  for (;;) {
    systeminfo::feedWatchdog();
    runOnce(waitForever);
  }
}

void System::checkCard() {
  if (!power.isScreenOn() || uptimeMs() - cardCheckedAtMs < cardCheckMs || fileJobs.isBusy()) return;
  cardCheckedAtMs = uptimeMs();
  fileJobs.submit([this] { files.pollCard(); });
}

void System::pressButton(ButtonId id, ButtonGesture gesture) {
  if (!lock.isLocked()) events.post({EventType::ButtonGesture, static_cast<int>(gesture), static_cast<uint32_t>(id)});
  if (notifications.currentAlert()) {
    notifications.answer(AlertOutcome::Dismissed);
    return;
  }
  const SystemSettings& s = settings.get();
  const bool isBoot = id == ButtonId::Boot;
  switch (gesture) {
    case ButtonGesture::ShortPress:
      perform(isBoot ? s.bootShort : s.powerShort);
      break;
    case ButtonGesture::DoublePress:
      perform(isBoot ? s.bootDouble : s.powerDouble);
      break;
    case ButtonGesture::LongPress:
      perform(isBoot ? s.bootLong : s.powerLong);
      break;
    case ButtonGesture::None:
      break;
  }
}

void System::perform(ButtonAction action) {
  const bool isHarmless = action == ButtonAction::ToggleScreen || action == ButtonAction::PlayPause || action == ButtonAction::VolumeUp || action == ButtonAction::VolumeDown;
  if (lock.isLocked() && !isHarmless) return;
  switch (action) {
    case ButtonAction::None:
      break;
    case ButtonAction::Back:
      if (!shell.closeOverlay()) apps.isHome() ? shell.openLauncher() : apps.back();
      break;
    case ButtonAction::Home:
      shell.closeAllOverlays();
      apps.home();
      break;
    case ButtonAction::ToggleScreen:
      power.isScreenOn() ? power.turnScreenOff() : power.turnScreenOn();
      break;
    case ButtonAction::Launcher:
      shell.closeAllOverlays();
      apps.home();
      loop.post([this] { shell.openLauncher(); });
      break;
    case ButtonAction::RecentApps:
      shell.toggleRecents();
      break;
    case ButtonAction::QuickSettings:
      shell.toggleQuickPanel();
      break;
    case ButtonAction::PlayPause:
      media.togglePause();
      break;
    case ButtonAction::VolumeUp:
    case ButtonAction::VolumeDown: {
      const int step = action == ButtonAction::VolumeUp ? 10 : -10;
      settings.change([step](SystemSettings& s) { s.mediaVolume = static_cast<uint8_t>(std::clamp(s.mediaVolume + step, 0, 100)); });
      shell.toast("Volume " + std::to_string(settings.get().mediaVolume) + "%");
      break;
    }
    case ButtonAction::Stopwatch:
      stopwatch.state() == RunState::Running ? stopwatch.pause() : stopwatch.start();
      shell.toast(stopwatch.state() == RunState::Running ? "Stopwatch started" : "Stopped at " + formatDuration(stopwatch.elapsedMs(), true));
      break;
    case ButtonAction::SleepMenu:
      shell.closeAllOverlays();
      apps.openOnTop("sleep");
      break;
  }
}

void System::factoryReset(bool eraseCard) {
  media.stop();
  video.close();
  recorder.finishNow();
  apps.home();
  fileJobs.submit(
      [this, eraseCard] {
        FileProgress progress;
        for (const StorageVolume& volume : files.volumes()) {
          if (!volume.isRemovable || eraseCard) files.eraseVolume(volume.root, progress);
        }
        store.eraseAll();
      },
      [this] {
        wifi.forgetAll();
        identity.renew();
        lock.removePin();
        mail.removeAccount();
        motion.clearCalibration();
        GameRecords::eraseAll();
        settings.reset();
        systeminfo::restart();
      });
}

void System::eraseTraces() {
  apps.home();
  loop.post([this] {
    apps.forgetRecent();
    notifications.clear();
    downloads.clearFinished();
    lookup.forget();
    ui::clipboard().clear();
    for (const AppDescriptor& descriptor : AppRegistration::all()) {
      if (descriptor.eraseTraces) descriptor.eraseTraces(*this);
    }
    store.erase("session");
  });
}

}  // namespace cyborg
