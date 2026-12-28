#pragma once

#include "../hardware/AudioCodec.h"
#include "../hardware/Buttons.h"
#include "../hardware/Display.h"
#include "../hardware/I2cBus.h"
#include "../hardware/Imu.h"
#include "../hardware/PowerChip.h"
#include "../hardware/RealTimeClock.h"
#include "../hardware/Touch.h"
#include "../hardware/Vibrator.h"
#include "../hardware/Volumes.h"
#include "../services/AlarmService.h"
#include "../services/AudioService.h"
#include "../services/BluetoothService.h"
#include "../services/CalendarService.h"
#include "../services/FileService.h"
#include "../services/JsonStore.h"
#include "../services/MediaPlayer.h"
#include "../services/MetronomeService.h"
#include "../services/MotionService.h"
#include "../services/NotificationService.h"
#include "../services/PowerService.h"
#include "../services/SettingsService.h"
#include "../services/TimeService.h"
#include "../services/TimerService.h"
#include "../services/VideoPlayer.h"
#include "../services/WifiService.h"
#include "../ui/Shell.h"
#include "AppManager.h"
#include "EventBus.h"
#include "JobRunner.h"
#include "MainLoop.h"
#include "Scheduler.h"

namespace cyborg {

// Owns everything and connects it. Applications reach any service through Page::system().
// Members are declared in the order they depend on each other.
class System {
 public:
  static System& instance();

  void begin();
  [[noreturn]] void run();
  void runOnce(uint32_t longestWaitMs);

  void pressButton(ButtonId id, ButtonGesture gesture);  // What the side buttons do, as chosen in the settings.
  void factoryReset(bool eraseCard);  // Restarts when done.

  MainLoop loop;
  EventBus events{loop};
  Scheduler scheduler;
  JobRunner fileJobs;  // Everything that changes the user's files, in order.
  JobRunner workJobs;  // Calculations, decoding and other short work.

  I2cBus i2c;
  Display display;
  Touch touch{i2c};
  Buttons buttons;
  Vibrator vibrator;
  PowerChip powerChip{i2c};
  RealTimeClock realTimeClock{i2c};
  Imu imu{i2c};
  AudioCodec audioCodec{i2c};
  SdCard sdCard;
  InternalFlash internalFlash;

  SettingsService settings{events};
  FileService files{events, sdCard, internalFlash};
  JsonStore store{files, workJobs};
  TimeService time{loop, events, scheduler, settings, realTimeClock};
  AudioService audio{events, settings, audioCodec};
  NotificationService notifications{events, scheduler, settings, time, audio, vibrator};
  AlarmService alarms{events, scheduler, time, notifications, store};
  TimerService timer{events, scheduler, time, notifications, store};
  StopwatchService stopwatch{events, time, store};
  CalendarService calendar{events, scheduler, time, notifications, store};
  MetronomeService metronome{events, audio};
  MotionService motion{events, settings, imu};
  WifiService wifi{loop, events, workJobs, scheduler, settings, time};
  BluetoothService bluetooth{loop, events, workJobs, settings};
  PowerService power;
  MediaPlayer media{loop, events, workJobs, files, audio, power};
  VideoPlayer video{loop, events, workJobs, files, audio};

  Shell shell{*this};
  AppManager apps{*this};

 private:
  System();
  void beginGraphics();
  void perform(ButtonAction action);
  void checkCard();

  EventBus::Subscription subscription;
  uint32_t cardCheckedAtMs = 0;
};

}  // namespace cyborg
