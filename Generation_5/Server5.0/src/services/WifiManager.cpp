#include "WifiManager.h"

#include <algorithm>
#include <utility>

#include "../core/Log.h"
#include "../core/Retained.h"

namespace cyborg {

namespace {

constexpr int64_t minuteUs = 60'000'000;
constexpr uint32_t scanLimitMs = 8'000, joinLimitMs = 12'000, addressLimitMs = 12'000, workLimitMs = 40'000;
constexpr uint32_t firstPauseMs = 2'000;
constexpr uint32_t watchEveryMs = 50;
constexpr int64_t longestHoldUs = 24 * 60 * minuteUs;
constexpr uint8_t strikesUntilHold = 3;

// Trying again at once can help against these and is pointless with the others.
bool isTransient(WifiTrouble trouble) {
  return trouble == WifiTrouble::AuthenticationFailed || trouble == WifiTrouble::AssociationTimeout || trouble == WifiTrouble::NoAddress || trouble == WifiTrouble::LinkLost;
}

}  // namespace

const char* textOf(WifiManager::State state) {
  switch (state) {
    case WifiManager::State::Off: return "off";
    case WifiManager::State::Scanning: return "scanning";
    case WifiManager::State::Joining: return "joining";
    case WifiManager::State::GettingAddress: return "getting an address";
    case WifiManager::State::Online: return "online";
    case WifiManager::State::Pausing: return "waiting to try again";
    case WifiManager::State::Hosting: return "network of its own";
  }
  return "";
}

void WifiManager::begin() {
  radio.begin([this](WifiRadio::Event event, WifiTrouble reason) {
    const uint32_t now = cycle;
    loop.post([this, event, reason, now] {
      if (now == cycle) on(event, reason);
    });
  });
}

bool WifiManager::hasWork() const {
  return std::any_of(tasks.begin(), tasks.end(), [](const NetworkTask* task) { return task->isDue(); });
}

int64_t WifiManager::nextDueUs() const {
  const Config& config = settings.get();
  if (!config.wifiIsOn || networks.all().empty()) return INT64_MAX;
  const int64_t next = retained().nextWifiUs;
  return config.wifiScanMinutes == 0 && !hasWork() ? INT64_MAX : next;
}

bool WifiManager::isDue() const { return !isBusy() && clock.nowUtcUs() >= nextDueUs(); }

void WifiManager::change(State state, uint32_t limitMs) {
  loop.cancel(timer);
  if (limitMs > 0) {
    timer = loop.after(limitMs, [this] {
      timer = 0;
      tooLate();
    });
  }
  if (current == state) return;
  current = state;
  if (changed) changed();
}

void WifiManager::start(bool wanted) {
  if (isBusy()) {
    isWanted |= wanted;
    return;
  }
  if (!settings.get().wifiIsOn && !wanted) return;
  // A large transfer would suffer. This can wait a little.
  if (!wanted && isRadioNeededElsewhere && isRadioNeededElsewhere()) {
    retained().nextWifiUs = clock.nowUtcUs() + 2 * minuteUs;
    return;
  }
  ++cycle;
  isWanted = wanted;
  onlyScans = false;
  hasTaskFailed = false;
  trouble = WifiTrouble::None;
  candidates.clear();
  if (!radio.on(SavedNetworks::randomAddress()) || !radio.startScan()) {
    trouble = WifiTrouble::DriverFailed;
    logError("wifi", "the radio did not start");
    return finish(false);
  }
  change(State::Scanning, scanLimitMs);
}

bool WifiManager::scanFor(std::function<void(const std::vector<WifiNetwork>&)> whenDone) {
  if (isBusy()) return false;
  ++cycle;
  isWanted = false;
  trouble = WifiTrouble::None;
  onlyScans = true;
  scanDone = std::move(whenDone);
  if (!radio.on(SavedNetworks::randomAddress()) || !radio.startScan()) {
    finish(false);
    return true;  // The answer has been given.
  }
  change(State::Scanning, scanLimitMs);
  return true;
}

void WifiManager::on(WifiRadio::Event event, WifiTrouble reason) {
  switch (event) {
    case WifiRadio::Event::ScanFinished:
      if (current == State::Scanning) scanned();
      break;
    case WifiRadio::Event::Associated:
      if (current == State::Joining) change(State::GettingAddress, addressLimitMs);
      break;
    case WifiRadio::Event::GotAddress:
      if (current == State::Joining || current == State::GettingAddress) online();
      break;
    case WifiRadio::Event::Failed:
      if (current == State::Joining || current == State::GettingAddress || current == State::Online) failed(reason);
      break;
  }
}

void WifiManager::tooLate() {
  switch (current) {
    case State::Scanning:
      radio.stopScan();
      return finish(false);
    case State::Joining:
      return failed(WifiTrouble::AssociationTimeout);
    case State::GettingAddress:
      return failed(WifiTrouble::NoAddress);
    case State::Online:
      return watchTasks();
    case State::Pausing:
      return join();
    case State::Hosting:
    case State::Off:
      return;
  }
}

void WifiManager::scanned() {
  const std::vector<WifiNetwork> visible = radio.takeScanResults();
  if (onlyScans) {
    if (scanDone) std::exchange(scanDone, nullptr)(visible);
    return finish(true);
  }
  if (!isWanted && !hasWork()) return finish(true);
  const Retained& kept = retained();
  const int64_t now = clock.nowUtcUs();
  for (const SavedNetwork& network : networks.all()) {
    const auto seen = std::find_if(visible.begin(), visible.end(), [&](const WifiNetwork& item) { return item.name == network.name; });
    if (seen == visible.end() && !network.isHidden) continue;
    if (!isWanted && kept.networkHeldUntilUs[network.place] > now) continue;
    // Somebody may have put up a network with the same name and no password.
    if (seen != visible.end() && seen->isOpen && !network.password.empty()) {
      logWarning("wifi", "\"%s\" is open here but should not be; left alone", network.name.c_str());
      continue;
    }
    candidates.push_back({network, seen == visible.end() ? WifiNetwork() : *seen, seen != visible.end()});
  }
  std::stable_sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) {
    return a.network.priority != b.network.priority ? a.network.priority > b.network.priority : a.seen.signal > b.seen.signal;
  });
  logInfo("wifi", "%u networks in reach, %u saved ones", static_cast<unsigned>(visible.size()), static_cast<unsigned>(candidates.size()));
  if (candidates.empty()) trouble = WifiTrouble::NotFound;
  candidate = 0;
  attempt = 0;
  tryNext();
}

void WifiManager::tryNext() {
  if (candidate >= candidates.size()) return finish(false);
  attempt = 0;
  const uint32_t day = clock.nowUtc() / 86'400;
  address = networks.addressFor(candidates[candidate].network, static_cast<AddressRule>(settings.get().wifiAddressRule), day);
  join();
}

void WifiManager::join() {
  const Candidate& item = candidates[candidate];
  ++attempt;
  change(State::Joining, joinLimitMs);
  if (!radio.join(item.network.name, item.network.password, address, item.isSeen ? &item.seen : nullptr)) failed(WifiTrouble::DriverFailed);
}

void WifiManager::failed(WifiTrouble reason) {
  trouble = reason;
  const SavedNetwork& network = candidates[candidate].network;
  logWarning("wifi", "\"%s\", attempt %u: %s", network.name.c_str(), static_cast<unsigned>(attempt), textOf(reason));
  joined.clear();
  for (NetworkTask* task : running) task->stop();
  running.clear();
  radio.leave();
  if (isTransient(reason) && attempt < settings.get().wifiAttempts) return change(State::Pausing, firstPauseMs << (attempt - 1));

  Retained& kept = retained();
  kept.networkTrouble[network.place] = static_cast<uint8_t>(reason);
  uint8_t& strikes = kept.networkStrikes[network.place];
  if (strikes < 255) ++strikes;
  // A network that does not want this device is left alone at once. The rest may pass, so that takes a few times.
  const bool isRefused = reason == WifiTrouble::AccessRefused;
  if (isRefused || strikes >= strikesUntilHold) {
    kept.networkHeldUntilUs[network.place] = clock.nowUtcUs() + (isRefused ? longestHoldUs : std::min<int64_t>(longestHoldUs, (60 * minuteUs) << std::min(strikes - strikesUntilHold, 5)));
  }
  ++candidate;
  tryNext();
}

void WifiManager::online() {
  const SavedNetwork& network = candidates[candidate].network;
  joined = network.name;
  Retained& kept = retained();
  kept.networkTrouble[network.place] = kept.networkStrikes[network.place] = 0;
  kept.networkHeldUntilUs[network.place] = 0;
  logInfo("wifi", "online in \"%s\"%s", joined.c_str(), isRandomAddress(address) ? ", with a random address" : "");
  running.clear();
  change(State::Online, watchEveryMs);
  startDueTasks();
  onlineSinceMs = uptimeMs();
}

// Also those that become due while another one keeps the server online.
void WifiManager::startDueTasks() {
  for (NetworkTask* task : tasks) {
    const bool hasRun = std::find(running.begin(), running.end(), task) != running.end();
    if (!task->isDue() || (hasRun && task->state() != NetworkTask::State::Done)) continue;
    if (!hasRun) running.push_back(task);
    task->start();
  }
}

void WifiManager::watchTasks() {
  startDueTasks();
  const bool isLate = uptimeMs() - onlineSinceMs >= workLimitMs;
  bool isWorking = false;
  for (NetworkTask* task : running) {
    const NetworkTask::State state = task->state();
    isWorking |= state == NetworkTask::State::Working && (!isLate || task->isPatient());
  }
  if (isWorking) return change(State::Online, watchEveryMs);
  bool anyFailed = false;
  for (NetworkTask* task : running) {
    if (task->state() != NetworkTask::State::Done) {
      logWarning("wifi", "%s: no answer from the internet", task->name());
      anyFailed = true;
    }
    task->stop();
  }
  const bool allFailed = anyFailed && std::none_of(running.begin(), running.end(), [](NetworkTask* task) { return task->state() == NetworkTask::State::Done; });
  running.clear();
  if (allFailed) return failed(WifiTrouble::NoInternet);
  finish(!anyFailed);
}

bool WifiManager::host(const std::string& name, const std::string& password) {
  if (isBusy()) {
    finish(true);
    retained().nextWifiUs = clock.nowUtcUs();
  }
  ++cycle;
  trouble = WifiTrouble::None;
  if (!radio.openNetwork(name, password, SavedNetworks::randomAddress())) {
    trouble = WifiTrouble::DriverFailed;
    logError("wifi", "the radio could not open a network");
    return false;
  }
  logInfo("wifi", "opened the network \"%s\"", name.c_str());
  joined = name;
  change(State::Hosting, 0);
  return true;
}

void WifiManager::stop() {
  if (current == State::Hosting) {
    radio.off();
    ++cycle;
    joined.clear();
    // What came up meanwhile is made up for at once.
    if (std::exchange(isWanted, false) || hasWork()) retained().nextWifiUs = std::min(retained().nextWifiUs, clock.nowUtcUs());
    return change(State::Off, 0);
  }
  if (isBusy()) finish(false);
}

void WifiManager::finish(bool isGood) {
  loop.cancel(timer);
  for (NetworkTask* task : running) task->stop();
  running.clear();
  radio.off();
  ++cycle;  // Events still under way belong to the past.
  joined.clear();
  if (onlyScans) {
    onlyScans = false;
    if (scanDone) std::exchange(scanDone, nullptr)({});
  } else {
    Retained& kept = retained();
    const Config& config = settings.get();
    if (isGood) trouble = WifiTrouble::None;
    kept.wifiFailures = isGood ? 0 : static_cast<uint8_t>(std::min(kept.wifiFailures + 1, 7));
    int64_t pause = static_cast<int64_t>(config.wifiScanMinutes == 0 ? 1 : config.wifiScanMinutes) * minuteUs;
    if (!isGood && hasWork()) pause = std::min<int64_t>((static_cast<int64_t>(config.wifiRetryMinutes) * minuteUs) << (kept.wifiFailures - 1), longestHoldUs);
    kept.nextWifiUs = clock.nowUtcUs() + pause;
  }
  isWanted = false;
  change(State::Off, 0);
}

}  // namespace cyborg
