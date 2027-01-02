#include "SettingsService.h"

#include <Preferences.h>

#include <type_traits>

#include "../core/Log.h"

namespace cyborg {

namespace {

constexpr const char* storageNamespace = "settings";
constexpr uint32_t saveDelayMs = 2000;

// The one list of persistent fields. NVS limits names to 15 characters.
template <typename Settings, typename Visitor>
void forEachField(Settings& settings, Visitor&& visit) {
  visit("brightness", settings.brightness);
  visit("screenTimeout", settings.screenTimeoutSeconds);
  visit("accent", settings.accent);
  visit("animations", settings.animations);
  visit("watchFace", settings.watchFace);
  visit("rotation", settings.rotationMode);
  visit("lockedEdge", settings.lockedOrientation);
  visit("mediaVolume", settings.mediaVolume);
  visit("alarmVolume", settings.alarmVolume);
  visit("gameVolume", settings.gameVolume);
  visit("gameMuted", settings.gameMuted);
  visit("uiSounds", settings.interfaceSounds);
  visit("haptics", settings.hapticFeedback);
  visit("silent", settings.silentMode);
  visit("timeZone", settings.timeZone);
  visit("use24Hour", settings.use24Hour);
  visit("dateFormat", settings.dateFormat);
  visit("autoTime", settings.automaticTime);
  visit("wifi", settings.wifiEnabled);
  visit("wifiScreenOff", settings.wifiOffWithScreen);
  visit("bluetooth", settings.bluetoothEnabled);
  visit("deviceName", settings.deviceName);
  visit("wifiAddress", settings.wifiAddress);
  visit("tellName", settings.tellsNetworksName);
  visit("quietScan", settings.scansQuietly);
  visit("joinOpen", settings.joinsOpenNetworks);
  visit("wifiOnDemand", settings.wifiOnlyWhenNeeded);
  visit("discoverable", settings.isAlwaysDiscoverable);
  visit("nameLookup", settings.nameLookup);
  visit("lookupInstead", settings.asksNetworkInstead);
  visit("preciseWeather", settings.preciseWeather);
  visit("lockAfter", settings.lockAfterSeconds);
  visit("lockShows", settings.showsMessagesWhenLocked);
  visit("mailCheck", settings.mailCheckMinutes);
  visit("mailNotifies", settings.mailNotifies);
  visit("mailSender", settings.mailShowsSender);
  visit("motionWake", settings.motionWake);
  visit("motionLevel", settings.motionThresholdMg);
  visit("touchWake", settings.touchToWake);
  visit("powerSaving", settings.powerSaving);
  visit("lightSleep", settings.lightSleepEnabled);
  visit("deepSleep", settings.deepSleepMinutes);
  visit("usbAwake", settings.stayAwakeOnUsb);
  visit("bootShort", settings.bootShort);
  visit("bootDouble", settings.bootDouble);
  visit("bootLong", settings.bootLong);
  visit("powerShort", settings.powerShort);
  visit("powerDouble", settings.powerDouble);
  visit("powerLong", settings.powerLong);
}

struct Loader {
  Preferences& preferences;

  void operator()(const char* name, std::string& value) const {
    if (preferences.isKey(name)) value = preferences.getString(name).c_str();
  }
  template <typename T>
  void operator()(const char* name, T& value) const {
    if (preferences.isKey(name)) value = static_cast<T>(preferences.getUShort(name));
  }
};

struct ChangeWriter {
  Preferences& preferences;
  const SystemSettings& previous;
  const SystemSettings& current;

  template <typename T>
  const T& previousOf(const T& value) const {
    const auto offset = reinterpret_cast<const char*>(&value) - reinterpret_cast<const char*>(&current);
    return *reinterpret_cast<const T*>(reinterpret_cast<const char*>(&previous) + offset);
  }

  template <typename T>
  void operator()(const char* name, const T& value) const {
    if (value == previousOf(value)) return;
    if constexpr (std::is_same_v<T, std::string>) {
      preferences.putString(name, value.c_str());
    } else {
      preferences.putUShort(name, static_cast<uint16_t>(value));
    }
  }
};

}  // namespace

void SettingsService::begin() {
  Preferences preferences;
  if (preferences.begin(storageNamespace, true)) {
    forEachField(current, Loader{preferences});
    preferences.end();
  }
  stored = current;
}

void SettingsService::saveIfDue() {
  if (dirty && uptimeMs() - dirtySinceMs >= saveDelayMs) saveNow();
}

void SettingsService::saveNow() {
  if (!dirty) return;
  dirty = false;
  Preferences preferences;
  if (!preferences.begin(storageNamespace, false)) {
    logError("settings", "storage is unavailable");
    return;
  }
  forEachField(static_cast<const SystemSettings&>(current), ChangeWriter{preferences, stored, current});
  preferences.end();
  stored = current;
}

void SettingsService::reset() {
  Preferences preferences;
  if (preferences.begin(storageNamespace, false)) {
    preferences.clear();
    preferences.end();
  }
  current = stored = SystemSettings{};
  dirty = false;
  events.post({EventType::SettingsChanged});
}

}  // namespace cyborg
