// The hardware layer of the server, played by the world of the tests.

#include <ff.h>
#include <diskio.h>

#include <algorithm>
#include <cstring>
#include <random>

#include "../../src/core/Platform.h"
#include "../../src/core/Retained.h"
#include "../../src/hardware/BleRadio.h"
#include "../../src/hardware/FirmwareSlot.h"
#include "../../src/hardware/FlashStore.h"
#include "../../src/hardware/NetSocket.h"
#include "../../src/hardware/SdCard.h"
#include "../../src/hardware/SleepControl.h"
#include "../../src/hardware/StatusLight.h"
#include "../../src/hardware/SystemClock.h"
#include "../../src/hardware/SystemFacts.h"
#include "../../src/hardware/TouchButton.h"
#include "../../src/hardware/UdpQuery.h"
#include "../../src/hardware/WifiRadio.h"
#include "../../src/services/TrustedGadgets.h"
#include "World.h"

namespace host {

namespace {

struct Event {
  uint64_t atUs;
  uint64_t order;
  std::function<void()> action;
};
uint64_t time = 1'000'000, order = 0;
std::vector<Event> events;
double clockUs = 1'000'000;  // What the server's own clock shows.

}  // namespace

uint64_t nowUs() { return time; }
int64_t trueUtcUs() { return trueUtcAtStartUs + static_cast<int64_t>(time); }
void schedule(uint64_t inUs, std::function<void()> action) { events.push_back({time + inUs, ++order, std::move(action)}); }

void advance(uint64_t us, double errorPpm) {
  const uint64_t end = time + us;
  while (true) {
    const auto next = std::min_element(events.begin(), events.end(), [](const Event& a, const Event& b) { return a.atUs != b.atUs ? a.atUs < b.atUs : a.order < b.order; });
    if (next == events.end() || next->atUs > end) break;
    const Event event = std::move(*next);
    events.erase(next);
    if (event.atUs > time) {
      clockUs += static_cast<double>(event.atUs - time) * (1 + errorPpm / 1e6);
      time = event.atUs;
    }
    event.action();
  }
  clockUs += static_cast<double>(end - time) * (1 + errorPpm / 1e6);
  time = end;
}

void pass(uint64_t us) { advance(us, awakeErrorPpm); }

void setButton(bool isPressed) {
  if (isButtonPressed == isPressed) return;
  isButtonPressed = isPressed;
  if (buttonChanged) buttonChanged();
}

void Card::read(uint32_t sector, uint8_t* target) {
  ++reads;
  const auto found = sectors.find(sector);
  if (found == sectors.end()) {
    std::memset(target, 0, 512);
  } else {
    std::memcpy(target, found->second.data(), 512);
  }
}

void Card::write(uint32_t sector, const uint8_t* data) {
  if (hasNoPower || writesUntilPowerCut == 0) return void(hasNoPower = true);
  if (writesUntilPowerCut > 0) --writesUntilPowerCut;
  ++writes;
  if (std::all_of(data, data + 512, [](uint8_t byte) { return byte == 0; })) {
    sectors.erase(sector);
  } else {
    std::memcpy(sectors[sector].data(), data, 512);
  }
}

void Card::format() {
  sectors.clear();
  isFormatted = true;
  std::vector<uint8_t> work(4096);
  const MKFS_PARM how{FM_FAT32 | FM_SFD, 1, 0, 0, 4096};
  if (f_mkfs("0:", &how, work.data(), static_cast<UINT>(work.size())) != FR_OK) std::abort();
}

}  // namespace host

// ---- What the FAT library asks for ----

extern "C" {

PARTITION VolToPart[FF_VOLUMES] = {{0, 0}, {1, 0}};
int ff_mutex_create(int) { return 1; }
void ff_mutex_delete(int) {}
int ff_mutex_take(int) { return 1; }
void ff_mutex_give(int) {}
void* ff_memalloc(unsigned size) { return std::malloc(size); }
void ff_memfree(void* memory) { std::free(memory); }

DSTATUS ff_disk_initialize(BYTE) { return host::card.isPresent ? 0 : STA_NODISK; }
DSTATUS ff_disk_status(BYTE) { return 0; }

DRESULT ff_disk_read(BYTE, BYTE* target, DWORD sector, UINT count) {
  if (!host::card.isPresent || host::card.failsReading) return RES_ERROR;
  for (UINT index = 0; index < count; ++index) host::card.read(static_cast<uint32_t>(sector + index), target + 512 * index);
  host::pass(30ULL * count + 60);
  return RES_OK;
}

DRESULT ff_disk_write(BYTE, const BYTE* data, DWORD sector, UINT count) {
  if (!host::card.isPresent || host::card.failsWriting) return RES_ERROR;
  for (UINT index = 0; index < count; ++index) host::card.write(static_cast<uint32_t>(sector + index), data + 512 * index);
  host::pass(40ULL * count + 300);
  return RES_OK;
}

DRESULT ff_disk_ioctl(BYTE, BYTE command, void* result) {
  if (command == GET_SECTOR_COUNT) *static_cast<LBA_t*>(result) = host::Card::sectorCount;
  if (command == GET_SECTOR_SIZE) *static_cast<WORD*>(result) = 512;
  if (command == GET_BLOCK_SIZE) *static_cast<DWORD*>(result) = 1;
  return RES_OK;
}

DWORD get_fattime(void) {
  const time_t now = static_cast<time_t>(cyborg::systemclock::nowUs() / 1'000'000);
  tm parts{};
  gmtime_r(&now, &parts);
  const int year = std::max(parts.tm_year - 80, 0);
  return static_cast<DWORD>(year) << 25 | static_cast<DWORD>(parts.tm_mon + 1) << 21 | static_cast<DWORD>(parts.tm_mday) << 16 | static_cast<DWORD>(parts.tm_hour) << 11 |
         static_cast<DWORD>(parts.tm_min) << 5 | static_cast<DWORD>(parts.tm_sec / 2);
}

}  // extern "C"

namespace cyborg {

// ---- Platform ----

uint64_t uptimeUs() { return host::nowUs() - host::bootedAtUs; }
uint32_t uptimeMs() { return static_cast<uint32_t>(uptimeUs() / 1000); }

void fillRandom(void* target, size_t length) {
  static std::mt19937 random(5);
  for (size_t index = 0; index < length; ++index) static_cast<uint8_t*>(target)[index] = static_cast<uint8_t>(random());
}

void writeToSerial(const char* text) { host::serialOutput += text; }
int readFromSerial() {
  if (host::serialInput.empty()) return -1;
  const int character = static_cast<uint8_t>(host::serialInput.front());
  host::serialInput.erase(0, 1);
  return character;
}
void feedWatchdog() {}

static bool isRaised = false;
void Signal::begin() {}
void Signal::wait(uint32_t longestMs) {
  const uint64_t end = host::nowUs() + longestMs * 1000ULL;
  while (!isRaised && host::nowUs() < end) host::pass(std::min<uint64_t>(1000, end - host::nowUs()));
  isRaised = false;
}
void Signal::raise() { isRaised = true; }
void Signal::raiseFromInterrupt() { isRaised = true; }

static Retained kept;
Retained& retained() { return kept; }
void forgetRetained() { kept = Retained(); }

namespace systemclock {
int64_t nowUs() { return static_cast<int64_t>(host::clockUs); }
void set(int64_t utcUs) { host::clockUs = static_cast<double>(utcUs); }
}  // namespace systemclock

namespace systemfacts {
uint32_t freeMemory() { return 120'000; }
uint32_t lowestFreeMemory() { return 90'000; }
uint32_t largestFreeBlock() { return host::largestFreeBlock; }
uint16_t batteryMillivolts() { return 0; }
void limitProcessor(bool) {}
}  // namespace systemfacts

// ---- Sleep, button, light ----

namespace sleepcontrol {
WakeReason startReason() { return host::startReason; }

WakeReason lightSleep(uint64_t durationUs, bool buttonMayWake) {
  ++host::lightSleeps;
  const uint64_t startedAt = host::nowUs(), end = startedAt + durationUs;
  while (host::nowUs() < end && !(buttonMayWake && host::isButtonPressed)) host::advance(std::min<uint64_t>(10'000, end - host::nowUs()), host::sleepErrorPpm);
  host::lightSleptUs += host::nowUs() - startedAt;
  return host::nowUs() < end ? WakeReason::Button : WakeReason::Timer;
}

void deepSleep(uint64_t durationUs, bool buttonMayWake) { throw host::DeepSleep{durationUs, buttonMayWake}; }
void restart() { throw host::Restart(); }
bool isUsbConnected() { return host::isUsbConnected; }
}  // namespace sleepcontrol

void TouchButton::begin(std::function<void()> changed, bool) { host::buttonChanged = std::move(changed); }
bool TouchButton::isPressed() const { return host::isButtonPressed; }

void StatusLight::begin() {}
void StatusLight::set(bool isOn) {
  if (isOn && !host::isLightOn) ++host::lightFlashes;
  host::isLightOn = isOn;
}

// ---- Card ----

static FATFS fileSystem;

SdCard::Result SdCard::on() {
  off();
  if (!host::card.isPresent) return Result::NoCard;
  if (f_mount(&fileSystem, "0:", 1) != FR_OK) {
    f_mount(nullptr, "0:", 0);
    return Result::NoFileSystem;
  }
  drive = 0;
  return Result::Ready;
}

void SdCard::off() {
  if (drive < 0) return;
  f_mount(nullptr, "0:", 0);
  drive = -1;
}

bool SdCard::answers() { return drive >= 0 && host::card.isPresent; }
void SdCard::holdPins() {}
void SdCard::releasePins() {}

// ---- Flash ----

std::optional<std::string> FlashStore::text(const char* key) const {
  const auto& items = host::flash[space];
  const auto found = items.find(key);
  if (found == items.end() || found->second.type != 0) return std::nullopt;
  return std::string(found->second.bytes.begin(), found->second.bytes.end());
}
std::optional<uint32_t> FlashStore::number(const char* key) const {
  const auto& items = host::flash[space];
  const auto found = items.find(key);
  if (found == items.end() || found->second.type != 1) return std::nullopt;
  uint32_t value = 0;
  std::memcpy(&value, found->second.bytes.data(), sizeof(value));
  return value;
}
std::vector<uint8_t> FlashStore::bytes(const char* key) const {
  const auto& items = host::flash[space];
  const auto found = items.find(key);
  return found == items.end() || found->second.type != 2 ? std::vector<uint8_t>() : found->second.bytes;
}
static bool put(const char* space, const char* key, uint8_t type, const void* data, size_t length) {
  if (std::strlen(key) > 15 || std::strlen(space) > 15) std::abort();  // The chip would refuse.
  if (host::card.hasNoPower) return true;
  const uint8_t* bytes = static_cast<const uint8_t*>(data);
  host::flash[space][key] = {type, std::vector<uint8_t>(bytes, bytes + length)};
  return true;
}
bool FlashStore::putText(const char* key, const std::string& value) { return put(space, key, 0, value.data(), value.size()); }
bool FlashStore::putNumber(const char* key, uint32_t value) { return put(space, key, 1, &value, sizeof(value)); }
bool FlashStore::putBytes(const char* key, const void* data, size_t length) { return put(space, key, 2, data, length); }
void FlashStore::remove(const char* key) { host::flash[space].erase(key); }
void FlashStore::clear() { host::flash[space].clear(); }

// ---- Firmware ----

bool FirmwareSlot::begin(uint32_t size) {
  host::receivedFirmware.clear();
  handle = 1;
  return size <= capacity();
}
bool FirmwareSlot::write(const void* data, size_t length) {
  const uint8_t* bytes = static_cast<const uint8_t*>(data);
  host::receivedFirmware.insert(host::receivedFirmware.end(), bytes, bytes + length);
  return handle != 0;
}
bool FirmwareSlot::finish(std::string&) {
  handle = 0;
  return host::isFirmwareSelected = true;
}
void FirmwareSlot::abandon() { handle = 0; }
uint32_t FirmwareSlot::capacity() const { return 0x1E0000; }
bool FirmwareSlot::isOnTrial() { return host::isOnTrial; }
void FirmwareSlot::confirm() { host::isOnTrial = false; }
std::string FirmwareSlot::runningSlot() { return "app0"; }

// ---- Wi-Fi ----

static uint32_t wifiRound = 0;

static void loseNetwork() {
  host::joinedNetwork = nullptr;
  for (auto& [handle, connection] : host::connections) connection->isOver = true;
  for (auto& connection : host::callers) connection->isOver = true;
  host::callers.clear();
}

bool isRandomAddress(const RadioAddress& address) { return (address[0] & 3) == 2; }
void WifiRadio::begin(Handler eventHandler) {
  handler = std::move(eventHandler);
  host::loseWifi = [this] {
    ++wifiRound;
    loseNetwork();
    handler(Event::Failed, WifiTrouble::LinkLost);
  };
}
bool WifiRadio::on(const RadioAddress&) {
  ++wifiRound;
  return isRunning = host::isWifiOn = true;
}
void WifiRadio::off() {
  ++wifiRound;
  isRunning = isHost = host::isWifiOn = false;
  host::ownNetwork.reset();
  loseNetwork();
}
static void later(uint64_t ms, std::function<void()> action) {
  host::schedule(ms * 1000, [action, round = wifiRound] {
    if (round == wifiRound) action();
  });
}
bool WifiRadio::openNetwork(const std::string& name, const std::string& password, const RadioAddress& address) {
  off();
  if (host::failsToHost) return false;
  host::ownNetwork = {name, password, address};
  ++host::timesHosted;
  host::pass(300'000);
  return isRunning = isHost = host::isWifiOn = true;
}
bool WifiRadio::startScan() {
  ++host::scans;
  later(1'700, [this] { handler(Event::ScanFinished, WifiTrouble::None); });
  return true;
}
void WifiRadio::stopScan() {}
std::vector<WifiNetwork> WifiRadio::takeScanResults() {
  std::vector<WifiNetwork> found;
  for (const host::Network& network : host::networks) {
    if (!network.isHidden) found.push_back({network.name, network.signal, 6, network.password.empty(), {}});
  }
  std::sort(found.begin(), found.end(), [](const WifiNetwork& a, const WifiNetwork& b) { return a.signal > b.signal; });
  return found;
}
bool WifiRadio::join(const std::string& name, const std::string& password, const RadioAddress& address, const WifiNetwork*) {
  ++wifiRound;
  host::joinings.push_back({name, address});
  const auto network = std::find_if(host::networks.begin(), host::networks.end(), [&](const host::Network& item) { return item.name == name; });
  const auto fail = [this](uint64_t ms, WifiTrouble trouble) { later(ms, [this, trouble] { handler(Event::Failed, trouble); }); };
  if (network == host::networks.end()) return fail(900, WifiTrouble::NotFound), true;
  if (network->answersNothing) return true;
  if (network->refuses) return fail(300, WifiTrouble::AccessRefused), true;
  if (network->password != password) return fail(3'000, WifiTrouble::WrongPassword), true;
  later(400, [this] { handler(Event::Associated, WifiTrouble::None); });
  if (network->hasNoDhcp) return true;
  later(900, [this, network = &*network] {
    host::joinedNetwork = network;
    handler(Event::GotAddress, WifiTrouble::None);
  });
  return true;
}
void WifiRadio::leave() {
  ++wifiRound;
  loseNetwork();
}
std::string WifiRadio::addressText() const { return isHost ? "192.168.4.1" : "192.168.0.23"; }
int8_t WifiRadio::signal() const { return -50; }

// ---- Connections ----

NetSocket::~NetSocket() {
  host::connections[handle]->isOver = true;
  host::connections.erase(handle);
}
int NetSocket::receive(void* target, size_t room) {
  host::Connection& connection = *host::connections[handle];
  if (connection.isLeft || connection.isOver) return broken;
  const size_t count = std::min(room, connection.toServer.size());
  std::memcpy(target, connection.toServer.data(), count);
  connection.toServer.erase(0, count);
  return static_cast<int>(count);
}
int NetSocket::send(const void* data, size_t length) {
  host::Connection& connection = *host::connections[handle];
  if (connection.isLeft || connection.isOver) return broken;
  const size_t count = std::min(length, connection.room - std::min(connection.room, connection.toGadget.size()));
  connection.toGadget.append(static_cast<const char*>(data), count);
  return static_cast<int>(count);
}
bool NetListener::open(uint16_t) {
  handle = 1;
  return host::isServerListening = true;
}
void NetListener::close() {
  if (handle >= 0) host::isServerListening = false;
  handle = -1;
}
std::unique_ptr<NetSocket> NetListener::accept() {
  if (handle < 0 || host::callers.empty()) return nullptr;
  static int lastHandle = 100;
  host::connections[++lastHandle] = host::callers.front();
  host::callers.erase(host::callers.begin());
  return std::make_unique<NetSocket>(lastHandle);
}

// ---- A time server ----

bool UdpQuery::start(const std::string& host, uint16_t, std::function<size_t(uint8_t*, size_t)> makeRequest, Answer answer) {
  if (!host::joinedNetwork || host.find("nowhere") != std::string::npos) return false;
  if (host::joinedNetwork->hasNoInternet) return true;
  uint8_t request[128];
  makeRequest(request, sizeof(request));
  std::array<uint8_t, 48> packet{};
  const bool isWrong = host::joinedNetwork->isTimeWrong;
  const auto stamp = [&](size_t at, int64_t utcUs) {
    const uint64_t seconds = static_cast<uint64_t>(utcUs / 1'000'000) + 2'208'988'800ULL, fraction = (static_cast<uint64_t>(utcUs % 1'000'000) << 32) / 1'000'000;
    for (int index = 0; index < 4; ++index) {
      packet[at + static_cast<size_t>(index)] = static_cast<uint8_t>(seconds >> (24 - 8 * index));
      packet[at + 4 + static_cast<size_t>(index)] = static_cast<uint8_t>(fraction >> (24 - 8 * index));
    }
  };
  packet[0] = 0x24;
  packet[1] = 2;
  std::copy_n(request + 40, 8, packet.begin() + 24);
  if (isWrong) packet[24] ^= 1;  // An answer to a question that nobody has asked.
  stamp(32, host::trueUtcUs() + 20'000);
  stamp(40, host::trueUtcUs() + 20'500);
  host::schedule(40'500, [answer, packet, round = wifiRound] {
    if (round == wifiRound) answer(packet.data(), packet.size());
  });
  return true;
}
void UdpQuery::stop() {}

// ---- Bluetooth ----

struct BleRadio::Stack {
  Handlers handlers;
};
std::string PeerAddress::text() const {
  char buffer[18];
  std::snprintf(buffer, sizeof(buffer), "%02x:%02x:%02x:%02x:%02x:%02x", bytes[5], bytes[4], bytes[3], bytes[2], bytes[1], bytes[0]);
  return buffer;
}
BleRadio::BleRadio() : stack(std::make_unique<Stack>()) {}
BleRadio::~BleRadio() { off(); }
void BleRadio::begin(Handlers handlers, TrustedGadgets& trusted) {
  stack->handlers = std::move(handlers);
  host::air.radio = this;
  host::air.handlers = &stack->handlers;
  host::air.trusted = &trusted;
}
bool BleRadio::on() {
  if (host::air.failsToStart) return false;
  if (!isRunning) ++host::air.starts;
  host::pass(isRunning ? 0 : 60'000);
  return isRunning = host::air.isOn = true;
}
void BleRadio::off() {
  if (!isRunning) return;
  stopAdvertising();
  for (uint16_t index = 0; index < host::air.links.size(); ++index) disconnect(index);
  isRunning = host::air.isOn = host::air.isListening = false;
}
bool BleRadio::startAdvertising(const Advertisement& advertisement) {
  stopAdvertising();
  host::air.advertisement = advertisement;
  host::air.advertisingSinceUs = host::nowUs();
  host::air.longestSilenceUs = std::max(host::air.longestSilenceUs, host::nowUs() - host::air.silentSinceUs);
  return host::air.isAdvertising = true;
}
void BleRadio::stopAdvertising() {
  if (host::air.isAdvertising) host::air.silentSinceUs = host::nowUs();
  host::air.isAdvertising = false;
}
bool BleRadio::isAdvertising() const { return host::air.isAdvertising; }
bool BleRadio::startListening(uint32_t durationMs) {
  if (!isRunning || host::air.isListening) return false;
  host::air.isListening = true;
  host::schedule(durationMs * 1000ULL, [] { host::air.isListening = false; });
  return true;
}
void BleRadio::stopListening() { host::air.isListening = false; }
bool BleRadio::isListening() const { return host::air.isListening; }
size_t BleRadio::longestFrame(uint16_t connection) const { return std::min<size_t>(host::air.links[connection].mtu - 3, 512); }
bool BleRadio::send(uint16_t connection, const uint8_t* frame, size_t length) {
  host::Air::Link& link = host::air.links[connection];
  if (!link.isOpen || link.toGadget.size() >= link.room) return false;
  if (host::card.hasNoPower) return true;
  link.toGadget.emplace_back(frame, frame + length);
  return true;
}
void BleRadio::setPace(uint16_t connection, LinkPace pace) { host::air.links[connection].pace = pace; }
void BleRadio::disconnect(uint16_t connection) {
  host::Air::Link& link = host::air.links[connection];
  if (!link.isOpen) return;
  link.isOpen = false;
  stack->handlers.disconnected(connection);
  if (link.ended) link.ended();
}
int BleRadio::connections() const {
  return static_cast<int>(std::count_if(host::air.links.begin(), host::air.links.end(), [](const host::Air::Link& link) { return link.isOpen; }));
}
void BleRadio::endUnreported() {}
int8_t BleRadio::signalOf(uint16_t) const { return -60; }

}  // namespace cyborg
