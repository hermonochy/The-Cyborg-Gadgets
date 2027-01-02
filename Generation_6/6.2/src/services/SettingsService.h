#pragma once

#include <cstdint>
#include <string>

#include "../core/EventBus.h"
#include "../hardware/PixelRotation.h"

namespace cyborg {

enum class AnimationLevel : uint8_t { Off, Reduced, Full };
enum class DateFormat : uint8_t { DayMonthYear, MonthDayYear, YearMonthDay };
enum class RotationMode : uint8_t { Automatic, Locked, Portrait, Landscape };
enum class MotionWake : uint8_t { Off, WristRaise, AnyMotion };
enum class ButtonAction : uint8_t {
  None, Back, Home, ToggleScreen, Launcher, RecentApps, QuickSettings, PlayPause, VolumeUp, VolumeDown, Stopwatch, SleepMenu,
};
inline constexpr int buttonActionCount = 12;
enum class WifiAddressRule : uint8_t { Factory, PerNetwork, Daily, EveryTime };
enum class NameLookup : uint8_t { Network, Quad9, DigitaleGesellschaft };  // Who is asked for the addresses of servers.

struct SystemSettings {
  uint8_t brightness = 60;
  uint16_t screenTimeoutSeconds = 20;
  uint8_t accent = 0;
  AnimationLevel animations = AnimationLevel::Full;
  uint8_t watchFace = 0;
  RotationMode rotationMode = RotationMode::Automatic;
  ScreenOrientation lockedOrientation = ScreenOrientation::Portrait;

  uint8_t mediaVolume = 60;
  uint8_t alarmVolume = 80;
  uint8_t gameVolume = 55;
  bool gameMuted = false;
  bool interfaceSounds = false;
  bool hapticFeedback = false;
  bool silentMode = false;

  std::string timeZone = "Europe/London";
  bool use24Hour = true;
  DateFormat dateFormat = DateFormat::DayMonthYear;
  bool automaticTime = true;

  bool wifiEnabled = false;
  bool wifiOffWithScreen = true;
  bool bluetoothEnabled = false;
  std::string deviceName = "Cyborg Watch";

  WifiAddressRule wifiAddress = WifiAddressRule::Daily;
  bool tellsNetworksName = false;     // Sends deviceName to each network that is joined.
  bool scansQuietly = true;           // Listens for networks instead of calling for them.
  bool joinsOpenNetworks = true;      // By itself, when they are saved. Anyone can set up one of the same name.
  bool wifiOnlyWhenNeeded = false;
  bool isAlwaysDiscoverable = false;  // By Bluetooth. Otherwise only while the Gadgets page is open.
  NameLookup nameLookup = NameLookup::Quad9;
  bool asksNetworkInstead = true;     // When the private lookup cannot be reached.
  bool preciseWeather = false;        // Otherwise the forecast is asked for a point within about a kilometre.
  uint16_t lockAfterSeconds = 0;      // After the screen went off. Only counts when there is a PIN.
  bool showsMessagesWhenLocked = false;

  uint16_t mailCheckMinutes = 60;     // Zero looks only when the Mail application is opened.
  bool mailNotifies = true;
  bool mailShowsSender = true;        // In notifications; otherwise only that something has arrived.

  MotionWake motionWake = MotionWake::WristRaise;
  uint8_t motionThresholdMg = 120;
  bool touchToWake = true;

  bool powerSaving = false;
  bool lightSleepEnabled = true;
  uint16_t deepSleepMinutes = 0;  // Zero never enters deep sleep automatically.
  bool stayAwakeOnUsb = true;

  ButtonAction bootShort = ButtonAction::Back;
  ButtonAction bootDouble = ButtonAction::RecentApps;
  ButtonAction bootLong = ButtonAction::QuickSettings;
  ButtonAction powerShort = ButtonAction::ToggleScreen;
  ButtonAction powerDouble = ButtonAction::Home;
  ButtonAction powerLong = ButtonAction::SleepMenu;
};

// Settings live in the NVS partition. Changes are written together shortly after the last one, and only
// the values that differ, to spare the flash.
class SettingsService {
 public:
  explicit SettingsService(EventBus& eventBus) : events(eventBus) {}

  void begin();
  const SystemSettings& get() const { return current; }

  // Example: settings.change([](SystemSettings& s) { s.brightness = 80; });
  template <typename Change>
  void change(Change&& apply) {
    apply(current);
    dirtySinceMs = uptimeMs();
    dirty = true;
    events.post({EventType::SettingsChanged});
  }

  void reset();
  void saveIfDue();
  void saveNow();

 private:
  EventBus& events;
  SystemSettings current;
  SystemSettings stored;
  bool dirty = false;
  uint32_t dirtySinceMs = 0;
};

}  // namespace cyborg
