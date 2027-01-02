#include "PrivacyLevel.h"

#include <tuple>

namespace cyborg {

namespace {

auto choices(const SystemSettings& s) {
  return std::make_tuple(s.wifiAddress, s.tellsNetworksName, s.scansQuietly, s.joinsOpenNetworks, s.wifiOnlyWhenNeeded, s.isAlwaysDiscoverable, s.nameLookup != NameLookup::Network, s.asksNetworkInstead,
                         s.preciseWeather);
}

}  // namespace

void applyPrivacy(SystemSettings& s, PrivacyLevel level) {
  if (level == PrivacyLevel::Custom) return;
  const bool isOpen = level == PrivacyLevel::Open, isStrict = level == PrivacyLevel::Strict;
  s.wifiAddress = isOpen ? WifiAddressRule::Factory : isStrict ? WifiAddressRule::EveryTime : WifiAddressRule::Daily;
  s.tellsNetworksName = isOpen;
  s.scansQuietly = !isOpen;
  s.joinsOpenNetworks = !isStrict;
  s.wifiOnlyWhenNeeded = isStrict;
  s.isAlwaysDiscoverable = isOpen;
  if (isOpen) {
    s.nameLookup = NameLookup::Network;
  } else if (s.nameLookup == NameLookup::Network) {
    s.nameLookup = NameLookup::Quad9;
  }
  s.asksNetworkInstead = !isStrict;
  s.preciseWeather = isOpen;
}

PrivacyLevel privacyOf(const SystemSettings& settings) {
  for (const PrivacyLevel level : {PrivacyLevel::Balanced, PrivacyLevel::Strict, PrivacyLevel::Open}) {
    SystemSettings changed = settings;
    applyPrivacy(changed, level);
    if (choices(changed) == choices(settings)) return level;
  }
  return PrivacyLevel::Custom;
}

}  // namespace cyborg
