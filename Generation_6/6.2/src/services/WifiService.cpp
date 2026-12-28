#include "WifiService.h"

#include <Preferences.h>

#include <algorithm>
#include <utility>

#include "../core/Log.h"

namespace cyborg {

namespace {

constexpr const char* storageNamespace = "networks";
constexpr int64_t retryDelaysMs[] = {5000, 15000, 60000, 300000};
constexpr int64_t connectTimeoutMs = 20000;
constexpr int64_t resyncAfterSeconds = 6 * 3600;

std::string keyFor(char kind, size_t index) { return std::string(1, kind) + std::to_string(index); }

}  // namespace

WifiService::WifiService(MainLoop& mainLoop, EventBus& eventBus, JobRunner& jobRunner, Scheduler& deadlineScheduler,
                         SettingsService& settingsService, TimeService& timeService)
    : loop(mainLoop), events(eventBus), jobs(jobRunner), scheduler(deadlineScheduler), settings(settingsService), time(timeService) {}

void WifiService::begin() {
  loadNetworks();
  radio.begin([this](WifiRadioEvent event) { loop.post([this, event] { handleRadio(event); }); });
  scheduler.add([this](int64_t) { return retryAtMs; },
                [this](int64_t) {
                  retryAtMs = noDeadline;
                  if (current == WifiState::Connecting) {
                    lastProblem = "No answer from the network";
                    current = WifiState::Idle;
                    jobs.submit([this] { radio.disconnect(); });
                    scheduleRetry();
                    events.post({EventType::WifiChanged});
                  } else if (current == WifiState::Idle) {
                    connectToBest();
                  }
                },
                false);
  if (settings.get().wifiEnabled) turnOn();
}

void WifiService::setEnabled(bool enabled) {
  if (enabled == settings.get().wifiEnabled) return;
  settings.change([enabled](SystemSettings& s) { s.wifiEnabled = enabled; });
  suspended = false;
  heldOff = false;
  if (enabled) {
    turnOn();
  } else {
    turnOff();
  }
}

void WifiService::turnOn() {
  current = WifiState::Idle;
  failedAttempts = 0;
  lastProblem.clear();
  jobs.submit([this, host = settings.get().deviceName, savePower = settings.get().powerSaving] { radio.on(host, savePower); },
              [this] {
                if (current == WifiState::Idle && !heldOff && !saved.empty()) connectToBest();
              });
  events.post({EventType::WifiChanged});
}

void WifiService::turnOff() {
  current = WifiState::Off;
  scanning = false;
  found.clear();
  retryAtMs = noDeadline;
  scheduler.invalidate();
  jobs.submit([this] { radio.off(); });
  events.post({EventType::WifiChanged});
}

void WifiService::suspend() {
  if (current == WifiState::Off) return;
  suspended = true;
  turnOff();
}

void WifiService::resume() {
  if (!suspended) return;
  suspended = false;
  if (settings.get().wifiEnabled) turnOn();
}

void WifiService::scan() {
  if (current == WifiState::Off || scanning) return;
  scanning = true;
  jobs.submit([this] {
    if (!radio.startScan()) loop.post([this] { handleRadio(WifiRadioEvent::ScanFinished); });
  });
  events.post({EventType::WifiChanged});
}

void WifiService::connectToBest() {
  if (saved.empty()) return;
  connectAfterScan = true;
  scan();
}

void WifiService::handleRadio(WifiRadioEvent event) {
  if (current == WifiState::Off) return;
  switch (event) {
    case WifiRadioEvent::ScanFinished:
      scanning = false;
      found = radio.takeScanResults();
      if (std::exchange(connectAfterScan, false) && current == WifiState::Idle) {
        const auto best = std::find_if(found.begin(), found.end(), [this](const WifiNetwork& network) { return isSaved(network.name); });
        if (best != found.end()) {
          connectSaved(best->name);
        } else {
          scheduleRetry();
        }
      }
      events.post({EventType::WifiScanFinished});
      return;
    case WifiRadioEvent::Connected: {
      current = WifiState::Connected;
      failedAttempts = 0;
      lastProblem.clear();
      retryAtMs = noDeadline;
      scheduler.invalidate();
      if (targetIsNew) {
        saved.erase(std::remove_if(saved.begin(), saved.end(), [this](const Credentials& item) { return item.name == target.name; }), saved.end());
        saved.insert(saved.begin(), target);
        if (saved.size() > maximumSavedNetworks) saved.pop_back();
        saveNetworks();
        targetIsNew = false;
      }
      logInfo("wifi", "connected to %s", target.name.c_str());
      if (settings.get().automaticTime && time.nowUtc() - time.lastSyncUtc() > resyncAfterSeconds) time.startNetworkSync();
      break;
    }
    case WifiRadioEvent::WrongPassword:
    case WifiRadioEvent::Disconnected:
      if (current == WifiState::Idle) return;
      lastProblem = event == WifiRadioEvent::WrongPassword ? "The password was not accepted" : "The connection was lost";
      current = WifiState::Idle;
      // A wrong password will not improve by itself, so only lost links are retried.
      if (event == WifiRadioEvent::Disconnected && !targetIsNew) scheduleRetry();
      break;
  }
  events.post({EventType::WifiChanged});
}

void WifiService::scheduleRetry() {
  if (heldOff || saved.empty()) return;
  constexpr int steps = sizeof(retryDelaysMs) / sizeof(retryDelaysMs[0]);
  retryAtMs = time.nowUtcMs() + retryDelaysMs[std::min(failedAttempts++, steps - 1)];
  scheduler.invalidate();
}

void WifiService::startConnecting(const Credentials& credentials, bool isNew) {
  if (current == WifiState::Off) return;
  target = credentials;
  targetIsNew = isNew;
  heldOff = false;
  lastProblem.clear();
  current = WifiState::Connecting;
  retryAtMs = time.nowUtcMs() + connectTimeoutMs;
  scheduler.invalidate();
  jobs.submit([this, credentials] { radio.connect(credentials.name, credentials.password); });
  events.post({EventType::WifiChanged});
}

void WifiService::connect(const std::string& name, const std::string& password) { startConnecting({name, password}, true); }

void WifiService::connectSaved(const std::string& name) {
  const auto network = std::find_if(saved.begin(), saved.end(), [&name](const Credentials& item) { return item.name == name; });
  if (network != saved.end()) startConnecting(*network, false);
}

void WifiService::disconnect() {
  heldOff = true;
  current = WifiState::Idle;
  retryAtMs = noDeadline;
  scheduler.invalidate();
  jobs.submit([this] { radio.disconnect(); });
  events.post({EventType::WifiChanged});
}

bool WifiService::isSaved(const std::string& name) const {
  return std::any_of(saved.begin(), saved.end(), [&name](const Credentials& item) { return item.name == name; });
}

std::vector<std::string> WifiService::savedNames() const {
  std::vector<std::string> names;
  for (const Credentials& item : saved) names.push_back(item.name);
  return names;
}

void WifiService::forget(const std::string& name) {
  saved.erase(std::remove_if(saved.begin(), saved.end(), [&name](const Credentials& item) { return item.name == name; }), saved.end());
  saveNetworks();
  if (target.name == name && current != WifiState::Off) disconnect();
  events.post({EventType::WifiChanged});
}

void WifiService::forgetAll() {
  saved.clear();
  saveNetworks();
}

void WifiService::loadNetworks() {
  Preferences preferences;
  if (!preferences.begin(storageNamespace, true)) return;
  const size_t count = preferences.getUShort("count");
  for (size_t index = 0; index < count && index < maximumSavedNetworks; ++index) {
    saved.push_back({preferences.getString(keyFor('n', index).c_str()).c_str(), preferences.getString(keyFor('p', index).c_str()).c_str()});
  }
  preferences.end();
}

void WifiService::saveNetworks() const {
  Preferences preferences;
  if (!preferences.begin(storageNamespace, false)) return;
  preferences.clear();
  preferences.putUShort("count", static_cast<uint16_t>(saved.size()));
  for (size_t index = 0; index < saved.size(); ++index) {
    preferences.putString(keyFor('n', index).c_str(), saved[index].name.c_str());
    preferences.putString(keyFor('p', index).c_str(), saved[index].password.c_str());
  }
  preferences.end();
}

}  // namespace cyborg
