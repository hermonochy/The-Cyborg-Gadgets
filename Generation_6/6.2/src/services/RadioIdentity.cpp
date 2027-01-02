#include "RadioIdentity.h"

#include <Preferences.h>

#include "../core/CivilTime.h"
#include "../hardware/SystemInfo.h"
#include "TimeService.h"

namespace cyborg {

namespace {

constexpr const char* storageNamespace = "privacy";
constexpr const char* secretName = "secret";
constexpr size_t secretBytes = 32;

std::string randomBytes(size_t count) {
  std::string bytes(count, '\0');
  systeminfo::fillRandom(bytes.data(), bytes.size());
  return bytes;
}

}  // namespace

const std::string& RadioIdentity::secret() {
  if (!key.empty()) return key;
  sinceStart = randomBytes(secretBytes);
  std::string stored(secretBytes, '\0');
  Preferences preferences;
  const bool isOpen = preferences.begin(storageNamespace, false);
  if (isOpen && preferences.isKey(secretName) && preferences.getBytes(secretName, stored.data(), stored.size()) == stored.size()) {
    key = stored;
  } else {
    key = randomBytes(secretBytes);
    if (isOpen) preferences.putBytes(secretName, key.data(), key.size());
  }
  preferences.end();
  return key;
}

void RadioIdentity::renew() {
  key = randomBytes(secretBytes);
  sinceStart = randomBytes(secretBytes);
  Preferences preferences;
  if (preferences.begin(storageNamespace, false)) preferences.putBytes(secretName, key.data(), key.size());
  preferences.end();
}

RadioAddress RadioIdentity::wifiAddressFor(const std::string& network) {
  switch (settings.get().wifiAddress) {
    case WifiAddressRule::Factory:
      return {};
    case WifiAddressRule::PerNetwork:
      return derivedRadioAddress(secret(), "network " + network);
    case WifiAddressRule::Daily:
      secret();
      return derivedRadioAddress(key, "day " + (time.isTrusted() ? std::to_string(time.nowUtc() / secondsPerDay) : sinceStart) + " " + network);
    case WifiAddressRule::EveryTime:
      break;
  }
  return randomRadioAddress();
}

RadioAddress RadioIdentity::idleWifiAddress() const { return settings.get().wifiAddress == WifiAddressRule::Factory ? RadioAddress{} : randomRadioAddress(); }

std::string RadioIdentity::wifiHostName() const { return settings.get().tellsNetworksName ? settings.get().deviceName : ""; }

}  // namespace cyborg
