#pragma once

#include <memory>
#include <string>
#include <vector>

#include "../core/EventBus.h"
#include "../core/JobRunner.h"
#include "../core/Scheduler.h"
#include "../hardware/WifiRadio.h"
#include "RadioIdentity.h"
#include "SettingsService.h"
#include "TimeService.h"

namespace cyborg {

enum class WifiState : uint8_t { Off, Idle, Connecting, Connected };

class WifiService {
 public:
  static constexpr size_t maximumSavedNetworks = 10;

  WifiService(MainLoop& mainLoop, EventBus& eventBus, JobRunner& jobRunner, Scheduler& deadlineScheduler, SettingsService& settingsService,
              TimeService& timeService, RadioIdentity& radioIdentity);

  void begin();

  // Whoever needs a connection holds one of these. Meanwhile the radio stays on, or comes back on, even with the screen
  // off or set to work only when needed; but not when the user has switched Wi-Fi off.
  using Use = std::shared_ptr<void>;
  [[nodiscard]] Use use();

  void setEnabled(bool enabled);
  bool isEnabled() const { return settings.get().wifiEnabled; }
  void scan();
  bool isScanning() const { return scanning; }
  const std::vector<WifiNetwork>& networks() const { return found; }

  void connect(const std::string& name, const std::string& password);  // Saves the network once it works.
  void connectSaved(const std::string& name);
  void disconnect();  // Stays disconnected until the user connects again or Wi-Fi is switched off and on.
  bool isSaved(const std::string& name) const;
  std::vector<std::string> savedNames() const;
  void forget(const std::string& name);
  void forgetAll();

  WifiState state() const { return current; }
  bool isConnected() const { return current == WifiState::Connected; }
  const std::string& targetName() const { return target.name; }
  const std::string& problem() const { return lastProblem; }  // Empty when the last attempt worked.
  const WifiLinkInfo& linkInfo() const { return link; }  // As of the last refresh.
  void refreshLink();                                    // Announces WifiChanged when the numbers have arrived.

  bool isResting() const { return isEnabled() && current == WifiState::Off; }  // Until somebody needs it.
  bool isAvailable() const;  // Connected, or able to be when somebody needs it.
  void syncTime();           // Asks the time servers, now or as soon as a resting radio is back.
  std::string timeSyncHint() const;
  void restart();  // Leaves the network and joins again, with a new address if the settings ask for one.

  void suspend();  // Turns the radio off without changing the setting; used while the screen is off or asleep.
  void resume();
  void shutDown();  // For good, whoever needs it.

 private:
  struct Credentials {
    std::string name;
    std::string password;
  };

  bool isWanted() const;
  void settle();  // Switches the radio on or off as it is wanted.
  void turnOn();
  void turnOff();
  void handleRadio(WifiRadioEvent event);
  void handleScanResults(std::vector<WifiNetwork> networks);
  void connectToBest();
  void startConnecting(const Credentials& credentials, bool isNew);
  void scheduleRetry();
  void setTimeout(uint32_t delayMs);
  void clearTimeout();
  void handleTimeout();
  void giveUp(const char* reason);
  void loadNetworks();
  void saveNetworks() const;

  MainLoop& loop;
  EventBus& events;
  JobRunner& jobs;
  Scheduler& scheduler;
  SettingsService& settings;
  TimeService& time;
  RadioIdentity& identity;
  EventBus::Subscription subscription;
  WifiRadio radio;
  std::vector<WifiNetwork> found;
  std::vector<Credentials> saved;
  Credentials target;
  std::string lastProblem;
  WifiState current = WifiState::Off;
  bool targetIsNew = false;
  bool scanning = false;
  bool connectAfterScan = false;
  bool heldOff = false;  // The user pressed Disconnect.
  bool suspended = false;
  bool hasEnded = false;
  bool isTimeWanted = false;
  int uses = 0;
  uint32_t lastUsedMs = 0;
  bool refreshing = false;
  WifiLinkInfo link;
  uint32_t session = 0;  // Counts connections and radio restarts, so that late answers can be told apart.
  int failedAttempts = 0;
  // Counted from start-up rather than by the clock, which network time may move at any moment.
  bool hasTimeout = false;
  uint32_t timeoutAtMs = 0;
};

}  // namespace cyborg
