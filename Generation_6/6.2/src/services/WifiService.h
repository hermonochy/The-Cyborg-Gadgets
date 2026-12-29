#pragma once

#include <string>
#include <vector>

#include "../core/EventBus.h"
#include "../core/JobRunner.h"
#include "../core/Scheduler.h"
#include "../hardware/WifiRadio.h"
#include "SettingsService.h"
#include "TimeService.h"

namespace cyborg {

enum class WifiState : uint8_t { Off, Idle, Connecting, Connected };

class WifiService {
 public:
  static constexpr size_t maximumSavedNetworks = 10;

  WifiService(MainLoop& mainLoop, EventBus& eventBus, JobRunner& jobRunner, Scheduler& deadlineScheduler, SettingsService& settingsService,
              TimeService& timeService);

  void begin();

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

  void suspend();  // Turns the radio off without changing the setting; used while the screen is off or asleep.
  void resume();

 private:
  struct Credentials {
    std::string name;
    std::string password;
  };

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
  bool refreshing = false;
  WifiLinkInfo link;
  uint32_t session = 0;  // Counts connections and radio restarts, so that late answers can be told apart.
  int failedAttempts = 0;
  // Counted from start-up rather than by the clock, which network time may move at any moment.
  bool hasTimeout = false;
  uint32_t timeoutAtMs = 0;
};

}  // namespace cyborg
