#include "Settings.h"

#include <charconv>
#include <variant>

#include "../core/Platform.h"

namespace cyborg {

namespace {

struct Definition {
  const char* key;
  std::variant<uint32_t Config::*, bool Config::*, std::string Config::*> place;
  uint32_t lowest = 0, highest = 1;
};

constexpr Definition definitions[] = {
    {"name", &Config::serverName, 1, 20},
    {"wifi.on", &Config::wifiIsOn},
    {"wifi.scan", &Config::wifiScanMinutes, 0, 1440},
    {"wifi.retry", &Config::wifiRetryMinutes, 1, 1440},
    {"wifi.attempts", &Config::wifiAttempts, 1, 5},
    {"wifi.address", &Config::wifiAddressRule, 0, 3},
    {"stream.on", &Config::streamingIsOn},
    {"stream.idle", &Config::streamIdleSeconds, 10, 3600},
    {"time.server1", &Config::timeServer1, 0, 63},
    {"time.server2", &Config::timeServer2, 0, 63},
    {"time.server3", &Config::timeServer3, 0, 63},
    {"time.sync", &Config::timeSyncHours, 1, 168},
    {"time.limit", &Config::timeLimitSeconds, 1, 3600},
    {"ble.advertise", &Config::advertiseMs, 20, 2000},
    {"ble.window", &Config::windowMs, 100, 5000},
    {"ble.listen", &Config::listenMinutes, 0, 1440},
    {"ble.listentime", &Config::listenSeconds, 1, 30},
    {"ble.idle", &Config::linkIdleSeconds, 10, 3600},
    {"power.attend", &Config::attentiveSeconds, 5, 3600},
    {"power.nap", &Config::napSeconds, 0, 300},
    {"power.deepafter", &Config::deepAfterMinutes, 0, 1440},
    {"power.deep", &Config::deepSleepSeconds, 5, 3600},
    {"light", &Config::lightIsUsed},
    {"log.detail", &Config::logIsDetailed},
    {"update.allowed", &Config::updatesAllowed},
    {"update.button", &Config::updatesNeedButton},
};

bool isPrintable(std::string_view text) {
  for (const char character : text) {
    if (static_cast<uint8_t>(character) < 0x20 || character == 0x7F) return false;
  }
  return true;
}

}  // namespace

int Settings::count() { return static_cast<int>(std::size(definitions)); }

void Settings::load() {
  config = Config();
  for (const Definition& item : definitions) {
    if (const auto* place = std::get_if<std::string Config::*>(&item.place)) {
      if (const auto value = store.text(item.key)) config.*(*place) = *value;
    } else if (const auto value = store.number(item.key); value && *value >= item.lowest && *value <= item.highest) {
      if (const auto* number = std::get_if<uint32_t Config::*>(&item.place)) config.*(*number) = *value;
      if (const auto* flag = std::get_if<bool Config::*>(&item.place)) config.*(*flag) = *value != 0;
    }
  }
  const std::vector<uint8_t> kept = store.bytes("id");
  if (kept.size() == sizeof(id)) {
    std::copy(kept.begin(), kept.end(), reinterpret_cast<uint8_t*>(&id));
  } else {
    fillRandom(&id, sizeof(id));
    store.putBytes("id", &id, sizeof(id));
  }
}

Settings::Item Settings::item(int index) const {
  const Definition& definition = definitions[index];
  Item item{definition.key, Type::Number, "", definition.lowest, definition.highest};
  if (const auto* text = std::get_if<std::string Config::*>(&definition.place)) {
    item.type = Type::Text;
    item.value = config.*(*text);
  } else if (const auto* flag = std::get_if<bool Config::*>(&definition.place)) {
    item.type = Type::Switch;
    item.value = config.*(*flag) ? "1" : "0";
  } else {
    item.value = std::to_string(config.*std::get<uint32_t Config::*>(definition.place));
  }
  return item;
}

int Settings::find(std::string_view key) const {
  for (int index = 0; index < count(); ++index) {
    if (key == definitions[index].key) return index;
  }
  return -1;
}

link::Status Settings::set(std::string_view key, std::string_view value) {
  const int index = find(key);
  if (index < 0) return link::Status::NotFound;
  const Definition& definition = definitions[index];
  bool isStored = false;
  if (const auto* text = std::get_if<std::string Config::*>(&definition.place)) {
    if (value.size() < definition.lowest || value.size() > definition.highest || !isPrintable(value)) return link::Status::InvalidRequest;
    config.*(*text) = value;
    isStored = store.putText(definition.key, std::string(value));
  } else {
    if (value == "on" || value == "true") value = "1";
    if (value == "off" || value == "false") value = "0";
    uint32_t number = 0;
    const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
    if (error != std::errc() || end != value.data() + value.size() || number < definition.lowest || number > definition.highest) return link::Status::InvalidRequest;
    if (const auto* place = std::get_if<uint32_t Config::*>(&definition.place)) config.*(*place) = number;
    if (const auto* flag = std::get_if<bool Config::*>(&definition.place)) config.*(*flag) = number != 0;
    isStored = store.putNumber(definition.key, number);
  }
  if (changed) changed();
  return isStored ? link::Status::Ok : link::Status::InternalError;
}

void Settings::reset() {
  for (const Definition& item : definitions) store.remove(item.key);
  config = Config();  // The identity stays: gadgets know the server by it.
  if (changed) changed();
}

}  // namespace cyborg
