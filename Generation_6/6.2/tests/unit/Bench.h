#pragma once

#include <cstdlib>
#include <fstream>
#include <sstream>

#include "../../src/core/EventBus.h"
#include "../../src/core/Scheduler.h"
#include "../../src/hardware/ButtonRecognizer.h"
#include "../../src/hardware/SleepControl.h"
#include "../../src/services/AlarmService.h"
#include "../../src/services/CalendarService.h"
#include "../../src/services/FileService.h"
#include "../../src/services/MetronomeService.h"
#include "../../src/services/MotionGestures.h"
#include "../../src/services/TimerService.h"
#include "../../src/services/WifiService.h"
#include "../host/HostState.h"
#include "../host/shim/Preferences.h"

using namespace cyborg;

// Everything the services need, freshly built for each test.
struct Bench {
  MainLoop loop;
  EventBus events{loop};
  Scheduler scheduler;
  JobRunner jobs{loop, {"jobs", 8192, 1, Core::System}};
  I2cBus bus;
  SdCard card;
  InternalFlash flash;
  RealTimeClock clock{bus};
  AudioCodec codec{bus};
  Vibrator vibrator;
  SettingsService settings{events};
  FileService files{events, card, flash};
  JsonStore store{files, jobs};
  TimeService time{loop, events, scheduler, settings, clock};
  RadioIdentity identity{settings, time};
  AudioService audio{events, settings, codec};
  NotificationService notifications{events, scheduler, settings, time, audio, vibrator};
  std::vector<Event> seen;
  EventBus::Subscription watcher;

  Bench() {
    if (std::system("rm -rf /sdcard /flash") != 0) std::abort();
    Preferences::store().clear();
    host::state().clockOffsetUs = 0;
    host::state().cardInserted = true;
    host::state().fastAudio = true;
    host::state().wifiJoins.clear();
    host::state().wifiRefusesAddress = false;
    watcher = events.subscribe([this](const Event& event) { seen.push_back(event); });
    settings.begin();
    jobs.begin();
    files.begin();
    time.begin();
    notifications.begin();
  }
  void advance(int64_t seconds) {
    host::state().clockOffsetUs += seconds * 1000000;
    pump();
  }
  void pump(int rounds = 5) {
    for (int round = 0; round < rounds; ++round) {
      loop.drain();
      scheduler.run(time.nowUtcMs());
      loop.wait(5);
    }
  }
  void setLocal(int year, int month, int day, int hour, int minute) {
    CivilTime local;
    local.year = year, local.month = month, local.day = day, local.hour = hour, local.minute = minute;
    time.setLocal(local);
    pump();
  }
  static std::string text(const std::string& path) {
    std::ifstream stream(path);
    std::stringstream content;
    content << stream.rdbuf();
    return content.str();
  }
  static void write(const std::string& path, const std::string& content) { std::ofstream(path) << content; }
};
// Background threads outlive each test, so benches are never destroyed.
inline Bench& newBench() { return *new Bench; }
