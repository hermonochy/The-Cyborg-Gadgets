// Pretend versions of every class in src/hardware that talks to a chip.
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/time.h>
#include <time.h>

#include <cmath>
#include <cstdio>
#include <random>
#include <thread>

#include "../../../src/config/Board.h"
#include "../../../src/hardware/AudioCodec.h"
#include "../../../src/hardware/Buttons.h"
#include "../../../src/hardware/Display.h"
#include "../../../src/hardware/HttpClient.h"
#include "../../../src/hardware/NameResolver.h"
#include "../../../src/hardware/SecureConnection.h"
#include "../../../src/hardware/NetworkTime.h"
#include "../../../src/hardware/RealTimeClock.h"
#include "../../../src/hardware/SleepControl.h"
#include "../../../src/hardware/SystemInfo.h"
#include "../../../src/hardware/Vibrator.h"
#include "../../../src/hardware/Volumes.h"
#include "../../../src/media/Inflater.h"
#include "../HostState.h"
#include "../shim/Arduino.h"

// Stand-ins for the vendor drivers that the hardware classes own.
class XPowersAXP2101 {};
class SensorPCF85063 {};
class SensorQMI8658 {};

HostSerial Serial;
bool hostLogEnabled = true;
int64_t hostClockOffsetUs() { return host::state().clockOffsetUs; }

namespace host {
State& state() {
  static State instance;
  return instance;
}
}  // namespace host

// The code under test sets and reads the system clock; on a PC that must stay inside the process.
static int64_t systemClockShift = 0;
extern "C" int __wrap_gettimeofday(struct timeval* tv, void*) {
  timespec now;
  clock_gettime(CLOCK_REALTIME, &now);
  tv->tv_sec = now.tv_sec + systemClockShift + host::state().clockOffsetUs / 1000000;
  tv->tv_usec = now.tv_nsec / 1000;
  return 0;
}
extern "C" int __wrap_settimeofday(const struct timeval* tv, const void*) {
  timespec now;
  clock_gettime(CLOCK_REALTIME, &now);
  systemClockShift = tv->tv_sec - now.tv_sec - host::state().clockOffsetUs / 1000000;
  return 0;
}

namespace cyborg {

using host::state;

bool I2cBus::begin() { return true; }
bool I2cBus::isPresent(uint8_t) { return true; }
bool I2cBus::write(uint8_t, uint8_t, uint8_t) { return true; }
bool I2cBus::read(uint8_t, uint8_t, uint8_t*, size_t) { return true; }

bool Display::begin() {
  state().screen.assign(board::screenWidth * board::screenHeight, 0);
  return true;
}
void Display::startFlush(const PixelArea& area, uint16_t* pixels, ScreenOrientation orientation) {
  const PixelArea target = toPanel(area, orientation, board::screenWidth, board::screenHeight);
  if (target.x % 2 || target.y % 2 || target.width % 2 || target.height % 2) std::abort();  // The panel only accepts even areas.
  std::vector<uint16_t> turned(static_cast<size_t>(area.width) * area.height);
  turnPixels(pixels, area.width, area.height, area.width, orientation, turned.data());
  for (int row = 0; row < target.height; ++row) {
    for (int column = 0; column < target.width; ++column) {
      const uint16_t pixel = turned[row * target.width + column];
      state().screen[(target.y + row) * board::screenWidth + target.x + column] = static_cast<uint16_t>(pixel << 8 | pixel >> 8);
    }
  }
}
void Display::waitForFlush() {}
void Display::startFrame(const ScreenFrame& frame) {
  constexpr int rowsAtOnce = 8;
  std::vector<uint16_t> turned(static_cast<size_t>(board::screenWidth) * rowsAtOnce);
  for (int row = 0; row < board::screenHeight; row += rowsAtOnce) {
    const int count = std::min(rowsAtOnce, board::screenHeight - row);
    turnFrameRows(frame, row, count, board::screenWidth, board::screenHeight, turned.data());
    for (int index = 0; index < count * board::screenWidth; ++index) {
      state().screen[static_cast<size_t>(row * board::screenWidth + index)] = static_cast<uint16_t>(turned[index] << 8 | turned[index] >> 8);
    }
  }
  ++state().framesShown;
}
void Display::setBrightness(uint8_t percent) { state().brightness = percent; }
void Display::sleep() { state().displayAsleep = true; }
void Display::wake(const std::function<void()>& prepare) {
  if (!state().displayAsleep) return;
  if (prepare) prepare();
  state().displayAsleep = false;
}

bool Touch::begin(std::function<void()> whenTouched) { return touched = std::move(whenTouched), true; }
bool Touch::read(TouchPoint& point) { return point = state().touch, state().touching; }
void Touch::setLowPower(bool) {}
void Touch::hibernate() {}
const char* Touch::controllerName() const { return "Pretend touch"; }

PowerChip::PowerChip(I2cBus& i2cBus) : bus(i2cBus) {}
PowerChip::~PowerChip() = default;
bool PowerChip::begin() { return true; }
BatteryReading PowerChip::read() { return state().battery; }
void PowerChip::powerOff() {}

RealTimeClock::RealTimeClock(I2cBus& i2cBus) : bus(i2cBus) {}
RealTimeClock::~RealTimeClock() = default;
bool RealTimeClock::begin() { return true; }
bool RealTimeClock::read(int64_t& utc) {
  timeval now;
  __wrap_gettimeofday(&now, nullptr);
  utc = now.tv_sec;
  return true;
}
void RealTimeClock::write(int64_t) {}

Imu::Imu(I2cBus& i2cBus) : bus(i2cBus) {}
Imu::~Imu() = default;
bool Imu::begin(std::function<void()> whenMotionDetected) { return motionDetected = std::move(whenMotionDetected), chip = std::make_unique<SensorQMI8658>(), true; }
void Imu::setMode(Mode newMode, uint8_t) { mode = newMode; }
bool Imu::read(Vector3& g, Vector3& rotation) { return g = state().acceleration, rotation = {}, true; }
void Imu::clearInterrupt() {}

bool AudioCodec::begin() { return speakerPresent = microphonesPresent = true; }
bool AudioCodec::start() { return state().audioRunning = running = true; }
void AudioCodec::stop() { state().audioRunning = running = false; }
bool AudioCodec::write(const int16_t* frames, size_t count) {
  if (state().captureAudio) state().heard.insert(state().heard.end(), frames, frames + count * 2);
  state().audioFrames += static_cast<int>(count);
  if (!state().fastAudio) {
    static auto next = std::chrono::steady_clock::now();
    next = std::max(next, std::chrono::steady_clock::now() - std::chrono::milliseconds(35)) + std::chrono::microseconds(count * 1000000 / sampleRate);
    std::this_thread::sleep_until(next - std::chrono::milliseconds(35));
  }
  return true;
}
bool AudioCodec::startCapture() { return capturing = true; }
void AudioCodec::stopCapture() { capturing = false; }
size_t AudioCodec::read(int16_t* frames, size_t count, uint32_t) {
  static float phase = 0;
  for (size_t index = 0; index < count; ++index, phase = std::fmod(phase + 6.2831853f * state().soundAround / sampleRate, 6.2831853f)) frames[index * 2] = frames[index * 2 + 1] = static_cast<int16_t>(std::sin(phase) * 12000);
  std::this_thread::sleep_for(std::chrono::microseconds(count * 1000000 / sampleRate));
  return count;
}

static bool makeFolder(const char* mountPoint) { return mkdir(mountPoint, 0775) == 0 || errno == EEXIST; }
static VolumeSpace spaceAt(const char* path) {
  struct statvfs info;
  if (statvfs(path, &info) != 0) return {};
  return {static_cast<uint64_t>(info.f_blocks) * info.f_frsize, static_cast<uint64_t>(info.f_blocks - info.f_bavail) * info.f_frsize};
}
bool SdCard::mount() { return mounted = state().cardInserted && makeFolder(mountPoint); }
void SdCard::unmount() { mounted = false; }
bool SdCard::probe() { return state().cardInserted; }
VolumeSpace SdCard::space() const { return spaceAt(mountPoint); }
const char* SdCard::typeName() const { return "SDHC/SDXC"; }
bool InternalFlash::mount() { return mounted = makeFolder(mountPoint); }
bool InternalFlash::format() { return true; }
VolumeSpace InternalFlash::space() const { return {20840448, 1310720}; }

bool Buttons::begin(Handler whenGesture, std::function<void()> whenPressed) {
  gesture = std::move(whenGesture);
  pressed = std::move(whenPressed);
  return true;
}
void Buttons::swallowCurrentPress() {}
bool Buttons::isDown(ButtonId) { return false; }

bool Vibrator::begin() { return true; }
void Vibrator::pulse(uint16_t) { ++state().vibrations; }

namespace sleepcontrol {
RetainedState& retained() {
  static RetainedState instance{};
  return instance;
}
WakeCause lightSleep(const WakeSources& sources) {
  ++state().lightSleeps;
  state().clockOffsetUs += static_cast<int64_t>(sources.timerMs) * 1000;
  return WakeCause::Timer;
}
bool deepSleep(const WakeSources&) { return true; }
WakeCause startupCause() { return WakeCause::PowerOn; }
void releaseHeldPins() {}
}  // namespace sleepcontrol

namespace systeminfo {
MemoryUsage internalMemory() { return {327680, 142000, 98304, 121000}; }
MemoryUsage largeMemory() { return {8388608, 6120000, 5900000, 5400000}; }
uint32_t cpuMegahertz() { return 240; }
void setCpuMegahertz(uint32_t) {}
uint64_t flashBytes() { return 33554432; }
uint32_t firmwareBytes() { return 3200000; }
uint32_t firmwareSlotBytes() { return 6291456; }
std::string chipDescription() { return "ESP32-S3 rev 2, 2 cores"; }
std::string frameworkVersion() { return "PC build"; }
const char* resetReason() { return "power on"; }
std::vector<TaskUsage> tasks() { return {{"interface", 1, 2, 9000, 12}, {"audio", 0, 12, 1800, 3}, {"IDLE0", 0, 0, 600, 84}}; }
void seedRandom() {}
void fillRandom(void* buffer, size_t length) {
  static std::mt19937 generator(12345);
  for (size_t index = 0; index < length; ++index) static_cast<uint8_t*>(buffer)[index] = static_cast<uint8_t>(generator());
}
bool lastResetWasLowVoltage() { return false; }
std::string takeCrashReport() { return ""; }
void watchThisTask() {}
void feedWatchdog() {}
void keepInternalMemoryFree() {}
void restart() { std::exit(0); }
}  // namespace systeminfo

static std::atomic<bool> syncRunning{false};
void NetworkTime::start(std::function<void()> whenSynchronised) {
  syncRunning = true;
  if (!state().networkTimeAnswers) return;
  std::thread([whenSynchronised] {
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    if (syncRunning) whenSynchronised();
  }).detach();
}
void NetworkTime::stop() { syncRunning = false; }

struct HttpClient::Connection {};
HttpClient::HttpClient() = default;
HttpClient::~HttpClient() = default;
void HttpClient::disconnect() { origin.clear(); }

static Mutex webMutex;

HttpResult HttpClient::fetch(const HttpRequest& request, const HeaderSink& headerSink, const Sink& sink, const std::atomic<bool>& cancelled) {
  host::State::WebPage page;
  bool isFound = false;
  {
    LockGuard guard(webMutex);
    state().webRequests.push_back(request.url);
    state().webDetails.push_back(request);
    isFound = state().webServer && state().webServer(request, page);
    for (auto item = state().web.rbegin(); item != state().web.rend() && !isFound; ++item) {
      if (request.url.compare(0, item->prefix.size(), item->prefix) != 0) continue;
      page = *item;
      isFound = true;
    }
  }
  if (!isFound) return {WebError::NameNotFound};
  for (int waited = 0; waited < page.delayMs; waited += 2) {
    if (cancelled) return {WebError::Cancelled};
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  if (page.error != WebError::None) return {page.error, 0, 0, false, ""};
  page.headers.status = page.status;
  if (!page.headers.isPacked) page.headers.length = static_cast<int64_t>(page.body.size());
  if (headerSink && !headerSink(page.headers)) return {WebError::Cancelled, page.status};
  if (page.body.size() > request.largestBody) return {WebError::TooLarge, page.status};
  Inflater inflater;
  for (size_t offset = 0; offset < page.body.size(); offset += 1000) {
    if (cancelled) return {WebError::Cancelled};
    const size_t length = std::min<size_t>(1000, page.body.size() - offset);
    const auto* data = reinterpret_cast<const uint8_t*>(page.body.data()) + offset;
    if (!(page.headers.isPacked ? inflater.write(data, length, sink) : sink(data, length))) return {cancelled ? WebError::Cancelled : WebError::NoMemory};
  }
  origin = request.url.substr(0, request.url.find('/', 8));
  return {page.status >= 200 && page.status < 300 ? WebError::None : WebError::HttpStatus, page.status, page.retryAfterSeconds, false, ""};
}

struct SecureConnection::Stack {
  std::shared_ptr<host::SecurePeer> peer;
  std::string arrived;
};
SecureConnection::SecureConnection() = default;
SecureConnection::~SecureConnection() = default;
bool SecureConnection::isOpen() const { return stack != nullptr; }
void SecureConnection::close() { stack.reset(); }
bool SecureConnection::fail(WebError reason, std::string explanation) {
  problem = reason;
  more = std::move(explanation);
  close();
  return false;
}
bool SecureConnection::open(const Target& target) {
  close();
  std::shared_ptr<host::SecurePeer> peer;
  WebError error = WebError::NameNotFound;
  if (state().secureServer) peer = state().secureServer(target, error);
  if (!peer) return fail(error);
  stack = std::make_unique<Stack>();
  stack->peer = std::move(peer);
  stack->arrived = stack->peer->greeting();
  return true;
}
size_t SecureConnection::read(void* buffer, size_t length, uint32_t timeoutMs, const std::atomic<bool>* cancelled) {
  if (!stack) return 0;
  for (uint32_t waited = 0; stack->arrived.empty(); ++waited) {
    if (cancelled && *cancelled) return fail(WebError::Cancelled), 0;
    if (stack->peer->hasLeft) return fail(WebError::NoConnection), 0;
    if (waited >= std::min<uint32_t>(timeoutMs, 200)) return problem = WebError::Timeout, 0;
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  // In uneven pieces, as from a network.
  static std::minstd_rand generator(7);
  const size_t count = std::min({length, stack->arrived.size(), static_cast<size_t>(1 + generator() % 1500)});
  std::memcpy(buffer, stack->arrived.data(), count);
  stack->arrived.erase(0, count);
  return count;
}
bool SecureConnection::write(const void* data, size_t length) {
  if (!stack || stack->peer->hasLeft) return fail(WebError::NoConnection);
  stack->arrived += stack->peer->receive({static_cast<const char*>(data), length});
  return true;
}
void names::setResolver(std::function<Answer(const char*, uint32_t&)>) {}

static std::string joinedNetwork;
const char* describe(WifiSecurity security) {
  static constexpr const char* names[] = {"Open", "WEP", "WPA", "WPA2", "WPA3", "Enterprise", "Secured"};
  return names[static_cast<int>(security)];
}
static std::function<void(WifiRadioEvent)> radioHandler;
void WifiRadio::begin(Handler whenChanged) { radioHandler = handler = std::move(whenChanged); }
bool WifiRadio::on(const WifiRadioOptions& wanted) {
  options = wanted;
  state().wifiHostName = wanted.hostName;
  state().wifiAddress = wanted.address;
  return state().wifiIsOn = true;
}
void WifiRadio::off() {
  joinedNetwork.clear();
  state().wifiIsOn = false;
}
bool WifiRadio::startScan(bool isQuiet) {
  state().scannedQuietly = isQuiet;
  std::thread([this] {
    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    handler(WifiRadioEvent::ScanFinished);
  }).detach();
  return true;
}
std::vector<WifiNetwork> WifiRadio::takeScanResults() { return state().networks; }
void WifiRadio::connect(const std::string& name, const std::string& password, const RadioAddress& address, const WifiNetwork* seen) {
  if (state().wifiRefusesAddress) return handler(WifiRadioEvent::AddressRefused);
  state().wifiAddress = address;
  state().wifiJoins.push_back({name, address, seen != nullptr});
  std::thread([this, name, password] {
    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    if (!state().wifiAnswers) return;
    const bool exists = std::any_of(state().networks.begin(), state().networks.end(), [&name](const WifiNetwork& network) { return network.name == name; });
    const bool accepted = password == state().wifiPassword;
    if (exists && accepted) joinedNetwork = name;
    handler(!exists ? WifiRadioEvent::NotFound : accepted ? WifiRadioEvent::Connected : WifiRadioEvent::WrongPassword);
  }).detach();
}
void WifiRadio::disconnect() { joinedNetwork.clear(); }
WifiLinkInfo WifiRadio::linkInfo() const {
  if (joinedNetwork.empty()) return {};
  return {joinedNetwork, "192.168.1.57", "192.168.1.1", "255.255.255.0", "192.168.1.1", state().wifiAddress.isFactory() ? "24:58:7C:0A:11:9E" : state().wifiAddress.text(), -54, 6};
}

struct BleRadio::Stack {
  Handlers handlers;
  bool linked = false;
};
BleRadio::BleRadio() : stack(std::make_unique<Stack>()) {}
BleRadio::~BleRadio() = default;
void BleRadio::begin(Handlers eventHandlers) { stack->handlers = std::move(eventHandlers); }
bool BleRadio::on() { return true; }
void BleRadio::off() {
  stack->linked = false;
  state().bleName.clear();
}
void BleRadio::setVisible(bool isVisible, const std::string& deviceName) { state().bleName = isVisible ? deviceName : ""; }
bool BleRadio::useAddress(const RadioAddress& address) {
  state().bleAddress = address;
  return true;
}
bool BleRadio::startScan(uint32_t) {
  std::thread([this] {
    for (const BleDevice& gadget : state().gadgets) stack->handlers.deviceFound(gadget);
    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    stack->handlers.scanFinished();
  }).detach();
  return true;
}
void BleRadio::stopScan() {}
bool BleRadio::connect(const std::string&, uint8_t) { return stack->linked = true; }
void BleRadio::disconnect() { stack->linked = false; }
bool BleRadio::isLinked() const { return stack->linked; }
bool BleRadio::hasRemoteLinkService() const { return stack->linked; }
bool BleRadio::send(const uint8_t* data, size_t length) { return stack->handlers.messageReceived({data, data + length}), true; }

}  // namespace cyborg

void host::dropWifi() {
  cyborg::joinedNetwork.clear();
  cyborg::radioHandler(cyborg::WifiRadioEvent::Disconnected);
}
