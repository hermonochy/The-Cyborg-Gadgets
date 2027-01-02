#include "Bench.h"

#include <ff.h>

#include <cstring>
#include <set>


namespace cyborg {

// ---- The server ----

Bench::Bench() {
  host::card = host::Card();
  host::card.format();
  host::flash.clear();
  host::networks.clear();
  host::joinings.clear();
  host::ownNetwork.reset();
  host::failsToHost = false;
  host::timesHosted = 0;
  host::scans = host::lightSleeps = host::lightFlashes = 0;
  host::lightSleptUs = 0;
  host::sleepErrorPpm = host::awakeErrorPpm = 0;
  host::isUsbConnected = host::isButtonPressed = false;
  host::isOnTrial = host::isFirmwareSelected = false;
  host::largestFreeBlock = 100'000;
  host::serialInput.clear();
  host::serialOutput.clear();
  host::air = host::Air();
  forgetRetained();
  systemclock::set(0);
  boot(WakeReason::PowerOn);
}

Bench::~Bench() { takeDown(); }

void Bench::boot(WakeReason reason) {
  host::startReason = reason;
  host::bootedAtUs = host::nowUs();
  host::pass(250'000);  // The chip's own start.
  ++boots;
  app = std::make_unique<ServerApp>();
  console = std::make_unique<Console>(*app);
  app->begin();
}

// The chip just stops. In C++ the objects still have to go, without leaving anything behind on the card.
void Bench::takeDown() {
  host::card.hasNoPower = true;
  host::card.failsReading = host::card.failsWriting = false;
  host::card.writesUntilPowerCut = -1;
  host::buttonChanged = nullptr;
  if (app) app->wifiRadio.off();  // What is still on its way there has nobody to go to.
  console.reset();
  app.reset();
  host::card.hasNoPower = false;
}

void Bench::turn() {
  const uint64_t before = host::nowUs();
  try {
    console->poll();
    app->runOnce();
  } catch (const host::DeepSleep& sleep) {
    ++deepSleeps;
    takeDown();
    const uint64_t end = host::nowUs() + sleep.durationUs;
    while (host::nowUs() < end && !(sleep.buttonMayWake && host::isButtonPressed)) host::advance(std::min<uint64_t>(10'000, end - host::nowUs()), host::sleepErrorPpm);
    deepSleptUs += host::nowUs() - before;
    boot(host::nowUs() < end ? WakeReason::Button : WakeReason::Timer);
  } catch (const host::Restart&) {
    takeDown();
    boot(WakeReason::Restart);
  }
  if (host::card.hasNoPower) cutPower();
  if (host::nowUs() == before) host::pass(20);  // Every turn takes some time.
}

void Bench::run(uint64_t ms) {
  for (const uint64_t end = host::nowUs() + ms * 1000; host::nowUs() < end;) turn();
}

void Bench::cutPower(uint64_t offMs) {
  takeDown();
  host::pass(offMs * 1000);
  systemclock::set(0);
  forgetRetained();
  boot(WakeReason::PowerOn);
}

void Bench::touch(uint64_t ms) {
  host::setButton(true);
  run(ms);
  host::setButton(false);
  run(100);
}

std::string Bench::say(const std::string& command) {
  host::serialOutput.clear();
  host::serialInput = command + "\n";
  turn();
  return host::serialOutput;
}

// ---- The card, as a computer would see it ----

namespace {

struct Mounted {
  Mounted() { f_mount(&system, "1:", 1); }
  ~Mounted() { f_mount(nullptr, "1:", 0); }
  FATFS system;
};

std::string native(const std::string& path) { return "1:" + path; }

}  // namespace

std::string Bench::contents(const std::string& path) {
  const Mounted mounted;
  auto file = std::make_unique<FIL>();
  if (f_open(file.get(), native(path).c_str(), FA_READ) != FR_OK) return "(missing)";
  std::string text(f_size(file.get()), '\0');
  UINT got = 0;
  f_read(file.get(), text.data(), static_cast<UINT>(text.size()), &got);
  f_close(file.get());
  text.resize(got);
  return text;
}

void Bench::put(const std::string& path, const std::string& contents) {
  app->volume.unmount();
  {
    const Mounted mounted;
    for (size_t slash = path.find('/', 1); slash != std::string::npos; slash = path.find('/', slash + 1)) f_mkdir(native(path.substr(0, slash)).c_str());
    auto file = std::make_unique<FIL>();
    UINT written = 0;
    f_open(file.get(), native(path).c_str(), FA_WRITE | FA_CREATE_ALWAYS);
    f_write(file.get(), contents.data(), static_cast<UINT>(contents.size()), &written);
    f_close(file.get());
  }
  app->volume.mount();
}

bool Bench::isThere(const std::string& path) {
  const Mounted mounted;
  FILINFO info;
  return f_stat(native(path).c_str(), &info) == FR_OK;
}

std::string Bench::damage() {
  const Mounted mounted;
  std::string found;
  std::set<DWORD> used;
  const auto follow = [&](DWORD cluster, uint64_t size, const std::string& name) {
    uint64_t length = 0;
    const uint64_t clusterBytes = mounted.system.csize * 512ULL;
    while (cluster >= 2 && cluster < mounted.system.n_fatent) {
      if (!used.insert(cluster).second) {
        found += name + " shares contents; ";
        return;
      }
      length += clusterBytes;
      host::Card::Sector sector;
      host::card.read(static_cast<uint32_t>(mounted.system.fatbase + cluster / 128), sector.data());
      DWORD next = 0;
      std::memcpy(&next, sector.data() + cluster % 128 * 4, 4);
      cluster = next & 0x0FFFFFFF;
      if (cluster == 0) found += name + " ends in free space; ";
    }
    if (length < size) found += name + " is shorter than it says; ";
  };
  const std::function<void(const std::string&)> walk = [&](const std::string& folder) {
    FF_DIR directory;
    if (f_opendir(&directory, native(folder).c_str()) != FR_OK) {
      found += folder + " cannot be opened; ";
      return;
    }
    follow(directory.obj.sclust == 0 ? static_cast<DWORD>(mounted.system.dirbase) : directory.obj.sclust, 0, folder);
    FILINFO info;
    while (f_readdir(&directory, &info) == FR_OK && info.fname[0]) {
      const std::string path = (folder == "/" ? "" : folder) + "/" + info.fname;
      if (info.fattrib & AM_DIR) {
        walk(path);
        continue;
      }
      auto file = std::make_unique<FIL>();
      if (f_open(file.get(), native(path).c_str(), FA_READ) != FR_OK) {
        found += path + " cannot be opened; ";
        continue;
      }
      follow(file->obj.sclust, f_size(file.get()), path);
      f_close(file.get());
    }
    f_closedir(&directory);
  };
  walk("/");
  return found;
}

// ---- A gadget ----

link::Status SimulatedLink::connect(const LinkOptions& options) {
  disconnect();
  if (!bench.runUntil([] { return host::air.isOn && host::air.isAdvertising; }, options.findMs)) return link::Status::ServerNotFound;
  if (options.serverId != 0 && host::air.advertisement.shortId != options.serverId) return link::Status::ServerNotFound;
  host::pass(20'000);
  host::Air& air = host::air;
  int free = 0;
  while (air.links[static_cast<size_t>(free)].isOpen) ++free;
  host::Air::Link& link = air.links[static_cast<size_t>(free)];
  link = host::Air::Link();
  link.isOpen = true;
  link.mtu = mtu;
  link.ended = [this] { slot = -1; };
  slot = free;
  air.radio->stopAdvertising();
  const uint16_t connection = static_cast<uint16_t>(slot);
  if (!air.handlers->connected(connection)) {
    link.isOpen = false;
    slot = -1;
    return link::Status::NotConnected;
  }
  bench.run(150);  // Looking for services.
  if (!hasKeys && options.pairingCode == 0) return link::Status::Ok;

  using Side = TrustedGadgets::Side;
  const bool isKnown = hasKeys && !air.trusted->keys(Side::Theirs, address).empty();
  if (!isKnown) {
    const bool mayPair = options.pairingCode != 0 && air.handlers->mayPair();
    const bool isRight = mayPair && options.pairingCode == air.handlers->pairingCode();
    hasKeys = false;
    if (mayPair && !isRight) air.handlers->pairingFailed(connection);
    const uint8_t keys[96] = {address.bytes[0]};
    if (!isRight || !air.trusted->keepKeys(Side::Theirs, address, keys, sizeof(keys)) || !air.trusted->keepKeys(Side::Ours, address, keys, sizeof(keys))) {
      disconnect();
      return link::Status::PairingFailed;
    }
    hasKeys = true;
  }
  link.security = {true, true, true, address};
  air.handlers->secured(connection, link.security);
  return link::Status::Ok;
}

void SimulatedLink::disconnect() {
  if (slot >= 0) host::air.radio->disconnect(static_cast<uint16_t>(slot));
  slot = -1;
}

bool SimulatedLink::passes(std::vector<uint8_t>& frame) {
  ++frames;
  if (framesUntilLoss >= 0 && framesUntilLoss-- == 0) return disconnect(), false;
  if (framesUntilDamage >= 0 && framesUntilDamage-- == 0) frame.back() ^= 0x10;
  return !(framesUntilGap >= 0 && framesUntilGap-- == 0);
}

bool SimulatedLink::send(const uint8_t* data, size_t length) {
  if (slot < 0) return false;
  std::vector<uint8_t> frame(data, data + length);
  host::pass(length * 8);  // One megabit in a second.
  if (passes(frame)) host::air.handlers->received(static_cast<uint16_t>(slot), frame.data(), frame.size());
  return true;
}

size_t SimulatedLink::receive(uint8_t* target, size_t room, uint32_t longestWaitMs) {
  const auto hasFrame = [this] { return slot >= 0 && !host::air.links[static_cast<size_t>(slot)].toGadget.empty(); };
  if (!target) {
    bench.run(longestWaitMs);
    return 0;
  }
  if (!hasFrame()) bench.runUntil([&] { return slot < 0 || hasFrame(); }, longestWaitMs);
  if (!hasFrame()) return 0;
  auto& waiting = host::air.links[static_cast<size_t>(slot)].toGadget;
  std::vector<uint8_t> frame = std::move(waiting.front());
  waiting.erase(waiting.begin());
  host::pass(frame.size() * 8);
  if (!passes(frame) || frame.size() > room) return 0;
  std::memcpy(target, frame.data(), frame.size());
  return frame.size();
}

Status Gadget::connect(uint32_t code, const std::string& name) {
  ConnectOptions options;
  options.gadgetName = name;
  options.gadgetKind = "test";
  options.pairingCode = code;
  return server.connect(options);
}

Status Gadget::pair() { return connect(bench.app->gadgets.code()); }

std::string pattern(size_t length, uint32_t seed) {
  std::string text(length, '\0');
  for (char& character : text) {
    seed = seed * 1'103'515'245 + 12'345;
    character = static_cast<char>(seed >> 16);
  }
  return text;
}

}  // namespace cyborg
