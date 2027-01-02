#include "ServerApp.h"

#include <algorithm>

#include "config/Version.h"
#include "core/Log.h"
#include "core/Retained.h"
#include "hardware/FirmwareSlot.h"
#include "hardware/SystemClock.h"
#include "hardware/SystemFacts.h"

namespace cyborg {

namespace {

constexpr uint32_t maintenanceMs = 3 * 60'000;
constexpr uint32_t eagerMs = 30'000;          // After the button or a gadget has called.
constexpr uint16_t eagerIntervalMs = 30;      // Between calls when somebody is probably listening.
constexpr uint16_t streamingIntervalMs = 500;  // Wi-Fi and Bluetooth share one antenna.
constexpr uint32_t strangerLimitMs = 20'000;  // For a gadget that connects and is not trusted.
constexpr uint32_t relaxAfterMs = 3'000;
constexpr uint32_t trialMs = 20'000;
constexpr uint32_t radioRetryMs = 10'000;
constexpr uint32_t memoryReserve = 28 * 1024;  // Of a piece. What starting the radios takes with some to spare.
constexpr int64_t dayUs = 86'400LL * 1'000'000;
constexpr size_t mostSightings = 12;

}  // namespace

ServerApp::ServerApp() {
  for (Service* service : std::initializer_list<Service*>{&system, &time, &files, &wifiService, &firmware, &settingsService, &gadgetService, &streams}) desk.add(*service);
}

// ---- Starting ----

void ServerApp::begin() {
  loop.begin();
  trial.set(trialMs);
  const WakeReason reason = sleepcontrol::startReason();
  card.releasePins();
  settings.load();
  log::setDetailed(settings.get().logIsDetailed);
  gadgets.load();
  networks.load();
  if (!pool.begin()) logError("server", "no memory for messages");
  connectParts();
  signals.begin();
  if (reason == WakeReason::PowerOn) forgetRetained();
  touchButton.begin([this] { loop.wakeFromInterrupt(); }, reason == WakeReason::PowerOn);
  system.startReason = reason;
  wokeUp(reason);
  updateInfo();
  startRadio();
}

void ServerApp::connectParts() {
  settings.changed = [this] {
    log::setDetailed(settings.get().logIsDetailed);
    signals.setUsed(settings.get().lightIsUsed);
    clock.setErrorLimit(settings.get().timeLimitSeconds);
    updateInfo();
  };
  signals.setUsed(settings.get().lightIsUsed);
  clock.setErrorLimit(settings.get().timeLimitSeconds);
  clock.changed = [this] {
    time.announceChange();
    updateInfo();
  };
  volume.stateChanged = [this](link::StorageState state) {
    retained().cardWasReady = state == link::StorageState::Ready;
    files.announceState(state);
    updateInfo();
  };
  wifi.begin();
  wifi.add(timeFetcher);
  wifi.add(streams.presence());
  wifiService.disconnecting = [this] { streams.closeAll(link::Status::WifiUnavailable); };
  streams.mustWait = [this] { return firmware.isAtWork(); };
  wifi.changed = [this] { wifiService.announceChange(); };
  wifi.isRadioNeededElsewhere = [this] { return files.hasOpenTransfers() || firmware.isAtWork(); };
  time.synchroniseNow = [this] {
    if (networks.all().empty()) return false;
    timeFetcher.request();
    wifi.start(true);
    return true;
  };
  system.discover = [this] { discover(); };
  system.restartSoon = [this] { restartSoon(); };
  firmware.isMaintenance = [this] { return system.isMaintenance; };
  firmware.restartSoon = [this] { restartSoon(); };
  gadgetService.openPairing = [this](uint32_t seconds) { openPairing(seconds); };
  gadgetService.accessChanged = [this] { refreshAccess(); };
  gadgetService.forgotten = [this](const PeerAddress& peer) {
    streams.closeThoseOf(peer);
    for (Session& session : sessions.all()) {
      if (!session.isOpen() || !(session.peer == peer)) continue;
      session.access = link::Access::Visitor;
      const uint16_t connection = session.connection;
      loop.after(300, [this, connection] { ble.disconnect(connection); });  // Once it has its answer.
    }
    updateInfo();
  };

  BleRadio::Handlers handlers;
  handlers.connected = [this](uint16_t connection) { return sessions.opened(connection); };
  handlers.disconnected = [this](uint16_t connection) { sessions.closed(connection); };
  handlers.received = [this](uint16_t connection, const uint8_t* frame, size_t length) { sessions.received(connection, frame, length); };
  handlers.secured = [this](uint16_t connection, const LinkSecurity& security) {
    sessions.secured(connection, security.peer, security.isAuthenticated ? gadgets.accessOf(security.peer) : link::Access::Visitor);
    loop.post([this, connection] { linkSecured(connection); });
  };
  handlers.pairingFailed = [this](uint16_t) { gadgets.pairingFailed(); };
  handlers.gadgetSeen = [this](const NearbyGadget& gadget) {
    loop.post([this, gadget] { gadgetSeen(gadget); });
  };
  handlers.mayPair = [this] { return gadgets.mayPair(); };
  handlers.pairingCode = [this] { return gadgets.code(); };
  handlers.accessOf = [this](const LinkSecurity& security) {
    return static_cast<uint8_t>(security.isAuthenticated ? gadgets.accessOf(security.peer) : link::Access::Visitor);
  };
  handlers.info = [this] {
    const std::lock_guard<std::mutex> lock(infoGuard);
    return info;
  };
  ble.begin(std::move(handlers), gadgets);
}

void ServerApp::wokeUp(WakeReason reason) {
  Retained& kept = retained();
  // Whatever happened: a clock that has gone back does not know the time.
  if (systemclock::nowUs() < kept.syncedAtUs) {
    const uint8_t level = kept.buttonIsHighWhenTouched;
    forgetRetained();
    kept.buttonIsHighWhenTouched = level;
  }
  if (kept.sleepStartedUs != 0) {
    clock.slept(static_cast<uint64_t>(std::max<int64_t>(systemclock::nowUs() - kept.sleepStartedUs, 0)));
    kept.sleepStartedUs = 0;
  }
  // Something in the bag may lie on the button. Without this, every start would take it for a new long touch.
  if (reason != WakeReason::Button && touchButton.isPressed()) button.ignoreUntilReleased(uptimeMs());
  if (reason == WakeReason::Timer) {
    window.set(settings.get().windowMs);
    return;
  }
  attend();
  if (reason == WakeReason::Button) {
    // A quick touch is over by now. A longer one is still to come from the reader.
    if (!touchButton.isPressed()) discover();
    return;
  }
  if (reason == WakeReason::Crash || reason == WakeReason::BrownOut) {
    ++kept.crashes;
    logError("server", reason == WakeReason::Crash ? "restarted after a crash" : "restarted because the supply voltage collapsed");
  }
  const bool hasCard = volume.mount() == link::Status::Ok;
  signals.flash(hasCard ? 1 : 3);
  logInfo("server", "%s %s, %u trusted gadgets, %u networks", firmwareName, firmwareVersion, static_cast<unsigned>(gadgets.count()), static_cast<unsigned>(networks.all().size()));
}

void ServerApp::startRadio() {
  unreported.set(strangerLimitMs);
  if (ble.on()) return keepAdvertising();
  logError("ble", "the radio did not start");
  restartSoon(radioRetryMs);  // The serial port answers until then.
}

// ---- Turn by turn ----

void ServerApp::runOnce() {
  feedWatchdog();
  for (const uint32_t number : sessions.takeClosed()) sessionEnded(number);
  readButton();
  const bool hasMore = desk.work();
  const bool isSending = sessions.sendWaiting();
  const uint32_t streamTurnMs = streams.work();
  keepLinks();
  keepSchedule();
  const PowerDecision decision = decidePower(facts(), settings.get());
  if (!hasMore && !isSending && decision.sleep != PowerDecision::Sleep::None) return sleep(decision);
  enter(decision.state);
  keepAdvertising();
  constexpr uint32_t idleTurnMs = 200;
  loop.runOnce(std::min(streamTurnMs, hasMore ? 0 : isSending ? 5 : button.needsAttention() ? 10 : idleTurnMs));
}

PowerFacts ServerApp::facts() const {
  PowerFacts facts;
  facts.connections = std::max(sessions.count(), ble.connections());
  facts.isTransferring = files.hasOpenTransfers();
  facts.isUpdating = firmware.isAtWork() || restartTimer != 0;
  facts.isStreaming = streams.isStreaming();
  facts.isProcessing = desk.isAtWork();
  facts.isOnline = wifi.state() == WifiManager::State::Online;
  facts.isWifiBusy = wifi.isBusy();
  facts.isListening = ble.isListening();
  facts.isMaintenance = system.isMaintenance;
  facts.isUsbConnected = sleepcontrol::isUsbConnected();
  facts.isButtonPressed = button.needsAttention() && !button.isStuck(uptimeMs());
  facts.isOnTrial = !isConfirmed && FirmwareSlot::isOnTrial();
  facts.isMemoryLow = systemfacts::largestFreeBlock() < memoryReserve;
  facts.isWindowOpen = window.isAhead() || eager.isAhead();
  facts.quietMs = quietMs();
  const Retained& kept = retained();
  int64_t next = wifi.nextDueUs();
  if (settings.get().listenMinutes > 0) next = std::min(next, kept.nextListenUs);
  if (next != INT64_MAX) facts.dueInMs = static_cast<uint64_t>(std::max<int64_t>(next - clock.nowUtcUs(), 0) / 1000);
  return facts;
}

void ServerApp::enter(PowerState state) {
  if (system.powerState == state) return;
  logDetail("power", "%s", textOf(state));
  system.powerState = state;
  // Copying and checking go faster at full speed. Waiting for the radio needs no more than half of it.
  const bool isHardWork = state == PowerState::Transferring || state == PowerState::Streaming || state == PowerState::Processing || state == PowerState::Updating;
  systemfacts::limitProcessor(!isHardWork);
  system.announcePower();
}

void ServerApp::attend() { retained().quietSinceUs = clock.nowUtcUs(); }

uint64_t ServerApp::quietMs() const { return static_cast<uint64_t>(std::max<int64_t>(clock.nowUtcUs() - retained().quietSinceUs, 0) / 1000); }

void ServerApp::sleep(const PowerDecision& decision) {
  // Somebody may be connecting at this very moment. Once the server has stopped calling, nobody can any more.
  ble.stopAdvertising();
  if (ble.connections() > 0) return;
  enter(decision.state);
  Retained& kept = retained();
  const bool isDeep = decision.sleep == PowerDecision::Sleep::Deep;
  // A button held down by something in the bag must not wake the server again at once.
  const bool buttonMayWake = !touchButton.isPressed();
  signals.off();
  ble.off();
  if (isDeep) volume.unmount();
  card.holdPins();
  kept.sleepStartedUs = systemclock::nowUs();
  if (isDeep) {
    ++kept.deepSleeps;
    sleepcontrol::deepSleep(decision.sleepMs * 1000, buttonMayWake);
  }
  ++kept.lightSleeps;
  const WakeReason reason = sleepcontrol::lightSleep(decision.sleepMs * 1000, buttonMayWake);
  card.releasePins();
  clock.slept(static_cast<uint64_t>(std::max<int64_t>(systemclock::nowUs() - kept.sleepStartedUs, 0)));
  kept.sleepStartedUs = 0;
  if (reason == WakeReason::Button) attend();  // The press itself is still to come.
  window.set(settings.get().windowMs);
  shown = Advertisement();
  startRadio();
}

// ---- The button ----

void ServerApp::readButton() {
  switch (button.update(touchButton.isPressed(), uptimeMs())) {
    case ButtonReader::Press::Short:
      logInfo("button", "short touch");
      discover();
      break;
    case ButtonReader::Press::Long:
      logInfo("button", "long touch");
      setMaintenance(!system.isMaintenance);
      break;
    case ButtonReader::Press::None:
      break;
  }
}

void ServerApp::discover() {
  attend();
  signals.flash(1);
  eager.set(eagerMs);
  if (!volume.isReady()) volume.mount();
  if (!networks.all().empty()) wifi.start(true);
  if (sessions.count() == 0 && !streams.isStreaming()) ble.startListening(settings.get().listenSeconds * 1000);
}

void ServerApp::setMaintenance(bool isOn) {
  attend();
  loop.cancel(maintenanceTimer);
  system.isMaintenance = isOn;
  signals.setWaiting(isOn);
  if (isOn) {
    gadgets.openWindow(maintenanceMs / 1000);
    maintenanceTimer = loop.after(maintenanceMs, [this] {
      maintenanceTimer = 0;
      setMaintenance(false);
    });
    eager.set(maintenanceMs);
  } else {
    gadgets.closeWindow();
    signals.flash(2);
  }
  logInfo("server", isOn ? "open for pairing and updates" : "closed for pairing and updates");
  updateInfo();
}

void ServerApp::openPairing(uint32_t seconds) {
  attend();
  gadgets.openWindow(seconds);
  updateInfo();
  loop.after(seconds * 1000 + 100, [this] { updateInfo(); });
}

void ServerApp::restartSoon(uint32_t inMs) {
  if (restartTimer != 0) return;
  restartTimer = loop.after(inMs, [this] {
    logInfo("server", "restarting");
    streams.closeAll(link::Status::Cancelled);
    wifi.stop();
    ble.off();
    volume.unmount();
    sleepcontrol::restart();
  });
}

// ---- Gadgets ----

void ServerApp::linkSecured(uint16_t connection) {
  const Session* session = sessions.findConnection(connection);
  if (!session || session->access == link::Access::Visitor) return;
  attend();
  logInfo("link", "gadget %s is here", session->peer.text().c_str());
  updateInfo();  // It may have been the first one.
}

void ServerApp::refreshAccess() {
  for (Session& session : sessions.all()) {
    if (session.isOpen() && session.access != link::Access::Visitor) session.access = gadgets.accessOf(session.peer);
  }
}

void ServerApp::sessionEnded(uint32_t number) {
  desk.sessionEnded(number);
  logInfo("link", "connection %u ended", static_cast<unsigned>(number));
}

void ServerApp::gadgetSeen(const NearbyGadget& gadget) {
  auto& list = system.sightings;
  std::erase_if(list, [&](const SystemService::Sighting& item) { return item.gadget.address == gadget.address; });
  if (list.size() >= mostSightings) list.pop_back();
  list.insert(list.begin(), {gadget, uptimeMs()});
  if (!gadget.isSeekingServer) return;
  // It will look for the server in a moment.
  attend();
  eager.set(eagerMs);
}

void ServerApp::keepLinks() {
  if (ble.connections() <= sessions.count()) {
    unreported.set(strangerLimitMs);
  } else if (!unreported.isAhead()) {
    ble.endUnreported();
    unreported.set(strangerLimitMs);  // The next one may come before the end of this one is seen here.
  }
  const uint32_t now = uptimeMs();
  for (Session& session : sessions.all()) {
    if (!session.isOpen() || session.isClosing) continue;
    const uint32_t idleMs = now - session.lastRequestMs;
    const bool isTrusted = session.access != link::Access::Visitor;
    if (isTrusted && idleMs < 1'000) attend();
    const LinkPace pace = idleMs < relaxAfterMs || files.hasOpenTransfers() || !desk.jobs.isEmpty() ? LinkPace::Fast : LinkPace::Relaxed;
    if (pace != session.pace) ble.setPace(session.connection, session.pace = pace);
    // Whoever waits for events may stay. Pairing takes its time.
    const bool mayStay = desk.isAtWork() || !session.listensTo.empty() || (!isTrusted && gadgets.mayPair() && idleMs < maintenanceMs);
    if (!mayStay && idleMs > (isTrusted ? settings.get().linkIdleSeconds * 1000 : strangerLimitMs)) {
      logInfo("link", "ending an unused connection");
      session.lastRequestMs = now;  // Once is enough.
      ble.disconnect(session.connection);
    }
  }
}

// ---- Work that comes round again ----

void ServerApp::keepSchedule() {
  Retained& kept = retained();
  const Config& config = settings.get();
  const int64_t now = clock.nowUtcUs();
  if (wifi.isDue() && desk.jobs.isEmpty()) wifi.start(false);
  if (config.listenMinutes > 0 && now >= kept.nextListenUs && sessions.count() == 0 && !wifi.isBusy() && !streams.isStreaming() && !ble.isListening()) {
    ble.startListening(config.listenSeconds * 1000);
    kept.nextListenUs = now + config.listenMinutes * 60'000'000LL;
  }
  if (now >= kept.nextTidyUs && clock.state() == link::TimeState::Valid && volume.isReady() && !desk.isAtWork()) {
    files.tidyUp(clock.nowUtc());
    kept.nextTidyUs = now + dayUs;
  }
  firmware.abandonIfForgotten();
  if (!isConfirmed && !trial.isAhead() && ble.isOn()) {
    if (FirmwareSlot::isOnTrial()) {
      FirmwareSlot::confirm();
      logInfo("update", "the new firmware works and stays");
    }
    isConfirmed = true;
  }
}

// ---- Being found ----

void ServerApp::keepAdvertising() {
  if (sessions.count() >= BleRadio::mostConnections) return;
  Advertisement wanted;
  wanted.name = settings.get().serverName;
  wanted.flags = system.flags();
  wanted.shortId = static_cast<uint32_t>(settings.serverId());
  const uint16_t usualMs = static_cast<uint16_t>(settings.get().advertiseMs);
  wanted.intervalMs = eager.isAhead() ? eagerIntervalMs : streams.isStreaming() ? std::max(usualMs, streamingIntervalMs) : window.isAhead() ? eagerIntervalMs : usualMs;
  if (ble.isAdvertising() && wanted == shown) return;
  if (ble.startAdvertising(wanted)) shown = wanted;
}

void ServerApp::updateInfo() {
  uint8_t buffer[64];
  link::ByteWriter out(buffer, sizeof(buffer));
  out.u8(link::oldestProtocolVersion).u8(link::protocolVersion).u64(settings.serverId()).u8(system.flags()).text(settings.get().serverName);
  const std::lock_guard<std::mutex> lock(infoGuard);
  info.assign(reinterpret_cast<const char*>(buffer), out.size());
}

}  // namespace cyborg
