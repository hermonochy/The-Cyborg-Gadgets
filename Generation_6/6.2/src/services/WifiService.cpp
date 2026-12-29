#include "WifiService.h"

#include <Preferences.h>

#include <algorithm>
#include <cstdlib>
#include <memory>
#include <utility>

#include "../core/Log.h"
#include "../hardware/SystemInfo.h"

namespace cyborg {

namespace {

constexpr const char* storageNamespace = "networks";
constexpr uint32_t retryDelaysMs[] = {2000, 15000, 60000, 300000, 900000};
constexpr uint32_t connectTimeoutMs = 20000;
constexpr uint32_t scanTimeoutMs = 15000;
constexpr int64_t resyncAfterSeconds = 6 * 3600;

std::string keyFor(char kind, size_t index) { return std::string(1, kind) + std::to_string(index); }

}  // namespace

WifiService::WifiService(MainLoop& mainLoop, EventBus& eventBus, JobRunner& jobRunner, Scheduler& deadlineScheduler,
                         SettingsService& settingsService, TimeService& timeService)
    : loop(mainLoop), events(eventBus), jobs(jobRunner), scheduler(deadlineScheduler), settings(settingsService), time(timeService) {}

void WifiService::begin() {
  loadNetworks();
  radio.begin([this](WifiRadioEvent event) { loop.post([this, event] { handleRadio(event); }); });
  scheduler.add([this](int64_t nowMs) { return hasTimeout ? nowMs + std::max<int32_t>(0, static_cast<int32_t>(timeoutAtMs - uptimeMs())) : noDeadline; },
                [this](int64_t) { handleTimeout(); }, false);
  if (settings.get().wifiEnabled) turnOn();
}

// ---- Timeouts ----

void WifiService::setTimeout(uint32_t delayMs) {
  hasTimeout = true;
  timeoutAtMs = uptimeMs() + delayMs;
  scheduler.invalidate();
}

void WifiService::clearTimeout() {
  hasTimeout = false;
  scheduler.invalidate();
}

void WifiService::handleTimeout() {
  if (static_cast<int32_t>(uptimeMs() - timeoutAtMs) < 0) return;
  hasTimeout = false;
  if (current == WifiState::Connecting) {
    jobs.submit([this] { radio.disconnect(); });
    giveUp("No answer from the network");
  } else if (scanning) {
    // The driver never reported the end of the scan.
    scanning = false;
    events.post({EventType::WifiScanFinished});
    if (std::exchange(connectAfterScan, false)) scheduleRetry();
  } else if (current == WifiState::Idle) {
    connectToBest();
  }
}

void WifiService::scheduleRetry() {
  if (heldOff || saved.empty()) return;
  constexpr int steps = sizeof(retryDelaysMs) / sizeof(retryDelaysMs[0]);
  setTimeout(retryDelaysMs[std::min(failedAttempts++, steps - 1)]);
}

void WifiService::giveUp(const char* reason) {
  logWarning("wifi", "%s: %s", target.name.c_str(), reason);
  lastProblem = reason;
  current = WifiState::Idle;
  clearTimeout();
  // A network that has never worked is not tried again by itself, but the saved ones are.
  if (!targetIsNew || !isSaved(target.name)) scheduleRetry();
  events.post({EventType::WifiChanged});
}

// ---- Radio ----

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
  const uint32_t mine = ++session;
  const auto works = std::make_shared<bool>(false);
  jobs.submit([this, works, host = settings.get().deviceName, savePower = settings.get().powerSaving,
               gentle = systeminfo::lastResetWasLowVoltage()] { *works = radio.on(host, savePower, gentle); },
              [this, works, mine] {
                if (mine != session) return;
                if (!*works) {
                  logError("wifi", "the radio did not start, %u KB internal memory free", static_cast<unsigned>(systeminfo::internalMemory().free / 1024));
                  lastProblem = "The radio did not start";
                  scheduleRetry();
                  events.post({EventType::WifiChanged});
                } else if (current == WifiState::Idle && !heldOff && !scanning) {
                  connectToBest();
                }
              });
  events.post({EventType::WifiChanged});
}

void WifiService::turnOff() {
  current = WifiState::Off;
  ++session;
  scanning = false;
  connectAfterScan = false;
  found.clear();
  link = {};
  clearTimeout();
  time.stopNetworkSync();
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
  // The radio cannot look for networks while it is joining one.
  if (current == WifiState::Off || current == WifiState::Connecting || scanning) return;
  scanning = true;
  if (current == WifiState::Idle) setTimeout(scanTimeoutMs);
  jobs.submit([this] {
    if (!radio.startScan()) loop.post([this] { handleRadio(WifiRadioEvent::ScanFinished); });
  });
  events.post({EventType::WifiChanged});
}

void WifiService::connectToBest() {
  if (saved.empty() || current != WifiState::Idle) return;
  connectAfterScan = true;
  scan();
}

void WifiService::handleRadio(WifiRadioEvent event) {
  if (current == WifiState::Off) return;
  switch (event) {
    case WifiRadioEvent::ScanFinished: {
      const auto results = std::make_shared<std::vector<WifiNetwork>>();
      jobs.submit([this, results] { *results = radio.takeScanResults(); }, [this, results, mine = session] {
        if (mine == session) handleScanResults(std::move(*results));
      });
      return;
    }
    case WifiRadioEvent::Connected:
      if (current != WifiState::Connecting) return;  // Too late: the user has moved on.
      current = WifiState::Connected;
      failedAttempts = 0;
      lastProblem.clear();
      clearTimeout();
      if (std::exchange(targetIsNew, false)) {
        saved.erase(std::remove_if(saved.begin(), saved.end(), [this](const Credentials& item) { return item.name == target.name; }), saved.end());
        saved.insert(saved.begin(), target);
        if (saved.size() > maximumSavedNetworks) saved.pop_back();
        saveNetworks();
      }
      logInfo("wifi", "connected to %s, %u KB internal memory free", target.name.c_str(), static_cast<unsigned>(systeminfo::internalMemory().free / 1024));
      link = {};
      link.name = target.name;
      refreshLink();
      if (settings.get().automaticTime && time.nowUtc() - time.lastSyncUtc() > resyncAfterSeconds) time.startNetworkSync();
      events.post({EventType::WifiChanged});
      return;
    case WifiRadioEvent::WrongPassword:
      if (current == WifiState::Connecting) return giveUp(targetIsNew ? "The password was not accepted" : "The network refused the saved password");
      [[fallthrough]];
    case WifiRadioEvent::NotFound:
    case WifiRadioEvent::Disconnected:
      if (current == WifiState::Connecting) return giveUp(event == WifiRadioEvent::NotFound ? "This network is out of range" : "The network did not accept the connection");
      if (current == WifiState::Connected) {
        link = {};
        giveUp("The connection was lost");
      }
      return;
  }
}

void WifiService::handleScanResults(std::vector<WifiNetwork> networks) {
  const bool wasAwaited = std::exchange(scanning, false);
  found = std::move(networks);
  // The results of a scan that was given up may still arrive; by then the timeout belongs to the next attempt.
  if (wasAwaited && current == WifiState::Idle) clearTimeout();
  if (std::exchange(connectAfterScan, false) && current == WifiState::Idle) {
    const auto best = std::find_if(found.begin(), found.end(), [this](const WifiNetwork& network) { return isSaved(network.name); });
    if (best != found.end()) {
      connectSaved(best->name);
    } else {
      scheduleRetry();
    }
  }
  events.post({EventType::WifiScanFinished});
}

void WifiService::refreshLink() {
  if (current != WifiState::Connected || refreshing) return;
  refreshing = true;
  const auto fresh = std::make_shared<WifiLinkInfo>();
  jobs.submit([this, fresh] { *fresh = radio.linkInfo(); }, [this, fresh, mine = session] {
    refreshing = false;
    if (mine != session || current != WifiState::Connected || fresh->name.empty()) return;
    const bool isNews = link.address != fresh->address || std::abs(link.signal - fresh->signal) >= 4;
    link = *fresh;
    if (isNews) events.post({EventType::WifiChanged});
  });
}

// ---- Joining and leaving ----

void WifiService::startConnecting(const Credentials& credentials, bool isNew) {
  if (current == WifiState::Off) return;
  target = credentials;
  targetIsNew = isNew;
  heldOff = false;
  scanning = false;
  connectAfterScan = false;
  lastProblem.clear();
  current = WifiState::Connecting;
  ++session;
  setTimeout(connectTimeoutMs);
  jobs.submit([this, credentials] { radio.connect(credentials.name, credentials.password); });
  events.post({EventType::WifiChanged});
}

void WifiService::connect(const std::string& name, const std::string& password) { startConnecting({name, password}, true); }

void WifiService::connectSaved(const std::string& name) {
  const auto network = std::find_if(saved.begin(), saved.end(), [&name](const Credentials& item) { return item.name == name; });
  if (network != saved.end()) startConnecting(*network, false);
}

void WifiService::disconnect() {
  if (current == WifiState::Off) return;
  heldOff = true;
  current = WifiState::Idle;
  ++session;
  link = {};
  clearTimeout();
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
