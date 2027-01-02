#pragma once

#include <cstdint>
#include <functional>
#include <vector>

#include "MainLoop.h"

namespace cyborg {

enum class EventType : uint8_t {
  MinuteChanged,
  TimeChanged,           // The clock, zone or format changed.
  BatteryChanged,
  WifiChanged,
  WifiScanFinished,
  BluetoothChanged,
  BluetoothDeviceFound,
  BluetoothMessage,
  SettingsChanged,
  StorageChanged,        // The SD card was inserted or removed.
  FilesChanged,          // A file operation finished.
  NotificationsChanged,
  AlertChanged,
  AlarmsChanged,
  TimerChanged,
  StopwatchChanged,
  CalendarChanged,
  AudioChanged,
  MediaChanged,
  VideoChanged,
  RecorderChanged,
  MetronomeBeat,         // value: beat index in the bar.
  MotionGesture,         // value: MotionGesture.
  OrientationSensed,     // value: ScreenOrientation, while something follows the watch.
  ButtonGesture,         // value: ButtonGesture, id: ButtonId.
  ScreenChanged,         // value: 1 when the display turned on.
  DownloadsChanged,
  LockChanged,           // The watch was locked or unlocked.
  MailChanged,           // Folders, messages, unsent mail or the account.
  ScriptChanged,         // A script has printed something, started or ended.
  Custom,                // Free for new applications: id identifies the application, value is its payload.
};

struct Event {
  EventType type;
  int32_t value = 0;
  uint32_t id = 0;
};

class EventBus {
 public:
  using Handler = std::function<void(const Event&)>;

  class Subscription {
   public:
    Subscription() = default;
    Subscription(EventBus* owner, uint32_t token) : bus(owner), id(token) {}
    Subscription(Subscription&& other) noexcept { *this = std::move(other); }
    Subscription& operator=(Subscription&& other) noexcept;
    ~Subscription() { reset(); }
    void reset();

   private:
    EventBus* bus = nullptr;
    uint32_t id = 0;
  };

  explicit EventBus(MainLoop& mainLoop) : loop(mainLoop) {}

  [[nodiscard]] Subscription subscribe(Handler handler);
  void post(Event event);  // Safe from any task; handlers run later on the interface task.

 private:
  struct Entry {
    uint32_t id;
    Handler handler;
  };

  void dispatch(const Event& event);
  void unsubscribe(uint32_t id);

  MainLoop& loop;
  std::vector<Entry> entries;
  uint32_t lastId = 0;
  int dispatchDepth = 0;
};

}  // namespace cyborg
