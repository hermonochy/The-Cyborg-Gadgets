#pragma once

#include <atomic>
#include <functional>
#include <vector>

#include "../core/EventBus.h"
#include "../core/JobRunner.h"
#include "../core/Scheduler.h"
#include "../hardware/Buttons.h"
#include "../hardware/Display.h"
#include "../hardware/PowerChip.h"
#include "../hardware/SleepControl.h"
#include "../hardware/Touch.h"

namespace cyborg {

class AlarmService;
class AudioService;
class BluetoothService;
class FileService;
class MotionService;
class NotificationService;
class RealTimeClock;
class SettingsService;
class TimeService;
class WifiService;

enum class AwakeLock : uint8_t {
  Screen,  // Keeps the display on, for example during video.
  System,  // Lets the display switch off but prevents light and deep sleep, for example during file copies.
};

// Decides when the screen dims and switches off, when the watch sleeps, and how it wakes.
class PowerService {
 public:
  class KeepAwake {
   public:
    KeepAwake() = default;
    KeepAwake(PowerService* owner, AwakeLock lockKind) : service(owner), kind(lockKind) {}
    KeepAwake(KeepAwake&& other) noexcept { *this = std::move(other); }
    KeepAwake& operator=(KeepAwake&& other) noexcept;
    ~KeepAwake() { release(); }
    void release();
    explicit operator bool() const { return service != nullptr; }

   private:
    PowerService* service = nullptr;
    AwakeLock kind = AwakeLock::Screen;
  };

  struct Parts {
    EventBus& events;
    Scheduler& scheduler;
    JobRunner& fileJobs;
    JobRunner& workJobs;
    JobRunner& radioJobs;
    SettingsService& settings;
    TimeService& time;
    FileService& files;
    AudioService& audio;
    AlarmService& alarms;
    NotificationService& notifications;
    WifiService& wifi;
    BluetoothService& bluetooth;
    MotionService& motion;
    Display& display;
    Touch& touch;
    Buttons& buttons;
    PowerChip& chip;
  };

  explicit PowerService(const Parts& serviceParts) : parts(serviceParts) {}

  // Continues a deep sleep that was only interrupted to check the clock. Runs before anything else starts.
  static void resumeDeepSleepIfEarly(RealTimeClock& clock);

  void begin();
  void run();  // Called on every pass of the main loop.

  void noteActivity();
  bool isScreenOn() const { return screenOn; }
  void turnScreenOn();
  void turnScreenOff();
  [[nodiscard]] KeepAwake keepAwake(AwakeLock kind);

  // Empty when sleeping is possible, otherwise the reason it is not.
  const char* sleepObstacle() const;
  static constexpr const char* usbObstacle = "USB power is connected";
  void enterLightSleep();  // At once and whatever the settings say. The screen goes off even if something keeps the chip awake.
  bool enterDeepSleep();  // Returns false if something prevented it.
  void powerOff();
  void restart();

  // Called before deep sleep, power-off and restart so that open applications can save their state.
  void onShutdown(std::function<void()> action) { shutdownActions.push_back(std::move(action)); }

  std::function<void()> beforeScreenOn;  // Draws what is to be seen first.
  std::function<void()> afterScreenOff;

  const BatteryReading& battery() const { return reading; }
  sleepcontrol::RetainedState retainedAtStart() const { return startState; }

 private:
  void updateBattery();
  void applyBrightness(bool dimmed);
  void applyCpuSpeed() const;
  void sleepLightly();
  void handleWake(WakeCause cause);
  uint64_t sleepTimerMs(bool isDeepSleep) const;
  void prepareToStop();

  Parts parts;
  EventBus::Subscription subscription;
  std::vector<std::function<void()>> shutdownActions;
  BatteryReading reading;
  sleepcontrol::RetainedState startState{};
  std::atomic<int> screenLocks{0};
  std::atomic<int> systemLocks{0};
  bool screenOn = true;
  bool dimmed = false;
  bool radiosSuspended = false;
  bool lightSleepRequested = false;
  uint32_t lastActivityMs = 0;
  uint32_t screenOffAtMs = 0;
  uint32_t awakeUntilMs = 0;
  uint32_t batteryReadAtMs = 0;
  uint8_t warnedPercent = 100;
};

}  // namespace cyborg
