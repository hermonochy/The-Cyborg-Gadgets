#pragma once

#include <string>

#include "../hardware/RadioAddress.h"
#include "SettingsService.h"

namespace cyborg {

class TimeService;

// Decides which address the watch shows to whom, so that networks and passers-by cannot recognise it.
class RadioIdentity {
 public:
  RadioIdentity(SettingsService& settingsService, TimeService& timeService) : settings(settingsService), time(timeService) {}

  RadioAddress wifiAddressFor(const std::string& network);  // While joined to it.
  RadioAddress idleWifiAddress() const;                     // While looking for networks.
  std::string wifiHostName() const;                         // Empty when the network is not to learn it.
  void renew();                                             // Forgets everything that could lead from old addresses to new ones.

 private:
  const std::string& secret();

  SettingsService& settings;
  TimeService& time;
  std::string key;
  std::string sinceStart;  // Stands in for the date until the clock has been set.
};

}  // namespace cyborg
