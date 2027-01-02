#include "StreamService.h"

#include <algorithm>
#include <utility>

#include "../core/Log.h"
#include "../hardware/SystemFacts.h"
#include "../storage/Paths.h"

namespace cyborg {

namespace {

using link::Access;
using link::Status;

constexpr size_t mostOffers = 8;
constexpr uint32_t lingerMs = 10'000;  // So that the next title finds the same network.
constexpr uint32_t progressEveryMs = 2'000;
constexpr uint32_t networkTurnMs = 50;
constexpr uint32_t memoryForWifi = 28 * 1024, memoryReserve = 10 * 1024;

struct MediaType {
  std::string_view extension;
  const char* name;
};
constexpr MediaType mediaTypes[] = {
    {"mp3", "audio/mpeg"},      {"wav", "audio/wav"},        {"aac", "audio/aac"},        {"m4a", "audio/mp4"},      {"m4b", "audio/mp4"},
    {"flac", "audio/flac"},     {"ogg", "audio/ogg"},        {"oga", "audio/ogg"},        {"opus", "audio/ogg"},     {"weba", "audio/webm"},
    {"wma", "audio/x-ms-wma"},  {"aif", "audio/aiff"},       {"aiff", "audio/aiff"},      {"amr", "audio/amr"},      {"mp4", "video/mp4"},
    {"m4v", "video/mp4"},       {"mov", "video/quicktime"},  {"avi", "video/x-msvideo"},  {"mkv", "video/x-matroska"}, {"webm", "video/webm"},
    {"mjpeg", "video/x-motion-jpeg"}, {"mjpg", "video/x-motion-jpeg"}, {"mpg", "video/mpeg"}, {"mpeg", "video/mpeg"}, {"ts", "video/mp2t"},
    {"3gp", "video/3gpp"},      {"ogv", "video/ogg"},        {"wmv", "video/x-ms-wmv"},   {"flv", "video/x-flv"},
};

const MediaType* typeOf(const std::string& path) {
  const std::string name = paths::folded(paths::nameOf(path));
  const size_t dot = name.rfind('.');
  if (dot == std::string::npos) return nullptr;
  const auto type = std::find_if(std::begin(mediaTypes), std::end(mediaTypes), [&](const MediaType& item) { return paths::folded(item.extension) == name.substr(dot + 1); });
  return type == std::end(mediaTypes) ? nullptr : type;
}

std::string randomText(size_t length, std::string_view alphabet) {
  std::string text(length, '\0');
  fillRandom(text.data(), length);
  // Both alphabets have a power of two of characters, so that none comes up more often.
  for (char& character : text) character = alphabet[static_cast<uint8_t>(character) % alphabet.size()];
  return text;
}
constexpr std::string_view hexDigits = "0123456789abcdef";
constexpr std::string_view clearLetters = "abcdefghijkmnpqrstuvwxyz23456789";  // None that look alike.

}  // namespace

StreamService::StreamService(Desk& desk, Volume& volume, PathLocks& locks, SavedNetworks& networks, WifiManager& wifi, WifiRadio& radio, const Settings& settings)
    : Service(link::ServiceId::Streaming, 1, "Streaming", "audio video http ranges own-network shared-network"),
      desk(desk),
      volume(volume),
      locks(locks),
      networks(networks),
      wifi(wifi),
      radio(radio),
      settings(settings) {
  server.find = [this](std::string_view target) {
    const auto offer = std::find_if(offers.begin(), offers.end(), [&](const MediaOffer& item) { return item.target == target; });
    return offer == offers.end() ? nullptr : &*offer;
  };
  server.sent = [this](uint32_t id, size_t bytes) {
    MediaOffer* offer = find(id);
    if (!offer) return;
    offer->sentBytes += bytes;
    touch(offer->owner);
  };
  server.ended = [this](uint32_t id, Status why) { end(id, why); };
}

std::span<const Operation> StreamService::operations() const {
  static constexpr Operation table[] = {
      {link::op::OpenStream, "OPEN", Access::Gadget, calls<&StreamService::open>},
      {link::op::CloseStream, "CLOSE", Access::Gadget, calls<&StreamService::close>},
      {link::op::Streams, "LIST", Access::Gadget, calls<&StreamService::list>},
  };
  return table;
}

// ---- What gadgets ask for ----

void StreamService::open(Call& call) {
  const std::string_view wanted = call.in.text();
  const uint8_t kind = call.in.u8();
  if (!call.isComplete()) return;
  const Config& config = settings.get();
  if (kind > static_cast<uint8_t>(Network::Shared)) return call.fail(Status::InvalidRequest);
  if (!config.wifiIsOn || !config.streamingIsOn) return call.fail(Status::WifiUnavailable, config.wifiIsOn ? "Streaming is switched off" : "Wi-Fi is switched off");

  std::string path;
  Entry entry;
  if (!call.succeeds(paths::check(wanted, call.session.access, paths::Purpose::Look, path)) || !call.succeeds(volume.prepare()) ||
      !call.succeeds(volume.isShortName(path) ? Status::InvalidPath : Status::Ok) || !call.succeeds(volume.stat(path, entry))) {
    return;
  }
  if (entry.type == link::EntryType::Folder) return call.fail(Status::IsADirectory);
  const MediaType* type = typeOf(path);
  if (!type) return call.fail(Status::InvalidRequest, "Only sound and video are streamed. The file service has the rest");

  const Network choice = static_cast<Network>(kind);
  if (choice == Network::Shared && networks.all().empty()) return call.fail(Status::WifiUnavailable, "No saved network");
  if (choice != network && !offers.empty()) return call.fail(Status::InUse, "Somebody streams over the other kind of network");
  if (mustWait && mustWait()) return call.fail(Status::Busy, "An update is being received");

  auto offer = std::find_if(offers.begin(), offers.end(), [&](const MediaOffer& item) { return item.owner == call.session.peer && paths::folded(item.path) == paths::folded(path); });
  if (offer == offers.end()) {
    if (offers.size() >= mostOffers) return call.fail(Status::Busy, "Too many streams are open");
    if (!isOpen() && systemfacts::largestFreeBlock() < memoryForWifi) return call.fail(Status::Busy, "Not enough memory");
    MediaOffer fresh;
    if (!fresh.lock.acquire(locks, path, PathLocks::Kind::Shared)) return call.fail(Status::InUse);
    if (choice != network) {  // No stream uses it any more, only the network may still be there.
      closeAll(Status::Ok);
      server.close();
      network = choice;
    }
    fresh.id = ++lastId;
    fresh.owner = call.session.peer;
    fresh.target = "/" + randomText(32, hexDigits) + "." + std::string(type->extension);
    fresh.path = path;
    fresh.type = type->name;
    fresh.size = entry.size;
    offers.push_back(std::move(fresh));
    offer = offers.end() - 1;
  }
  touch(call.session.peer);
  logInfo("stream", "%s for %s", path.c_str(), call.session.peer.text().c_str());
  if (isOpen()) {
    offer->isKnown = true;
    return describe(*offer, call.out);
  }
  if (waiting.empty()) progress.set(progressEveryMs);
  waiting.push_back({call.later(), offer->id});
}

void StreamService::describe(const MediaOffer& offer, link::ByteWriter& out) const {
  const bool isOwn = network == Network::Own;
  out.u32(offer.id).u8(static_cast<uint8_t>(network)).text(wifi.networkName()).text(isOwn ? password : "").text(radio.addressText());
  out.u16(MediaServer::port).text(offer.target).text(offer.type).u32(offer.size).u16(static_cast<uint16_t>(settings.get().streamIdleSeconds));
}

void StreamService::close(Call& call) {
  const uint32_t id = call.in.u32();
  if (!call.isComplete()) return;
  const MediaOffer* offer = find(id);
  if (!offer) return call.fail(Status::NotFound);
  if (!(offer->owner == call.session.peer) && call.session.access < Access::Owner) return call.fail(Status::PermissionDenied);
  end(id, Status::Ok);
}

void StreamService::list(Call& call) {
  call.out.u8(static_cast<uint8_t>(network)).text(isOpen() ? wifi.networkName() : "").u8(0);
  const size_t place = call.out.size() - 1;
  uint8_t count = 0;
  for (const MediaOffer& offer : offers) {
    if (call.out.remaining() < offer.path.size() + 20) break;
    call.out.u32(offer.id).text(offer.path).u32(offer.size).u64(offer.sentBytes).u8(server.isServing(offer.id)).u8(offer.owner == call.session.peer);
    ++count;
  }
  call.out.putU8(place, count);
}

// The stream itself does not need Bluetooth. Only a gadget that has gone before it knew the address cannot use it.
void StreamService::gadgetLeft(uint32_t session) {
  std::vector<uint32_t> useless;
  std::erase_if(waiting, [&](const Waiting& item) {
    if (item.ticket.session == session) useless.push_back(item.offer);
    return item.ticket.session == session;
  });
  for (const uint32_t id : useless) {
    const MediaOffer* offer = find(id);
    const bool isAwaited = std::any_of(waiting.begin(), waiting.end(), [id](const Waiting& item) { return item.offer == id; });
    if (offer && !offer->isKnown && !isAwaited) end(id, Status::Cancelled);
  }
}

// ---- Keeping it going ----

MediaOffer* StreamService::find(uint32_t id) {
  const auto offer = std::find_if(offers.begin(), offers.end(), [id](const MediaOffer& item) { return item.id == id; });
  return offer == offers.end() ? nullptr : &*offer;
}

// A gadget that listens to one title keeps the next ones, too.
void StreamService::touch(const PeerAddress& owner) {
  for (MediaOffer& offer : offers) {
    if (offer.owner == owner) offer.unused.set(settings.get().streamIdleSeconds * 1000);
  }
}

void StreamService::end(uint32_t id, Status why) {
  const auto offer = std::find_if(offers.begin(), offers.end(), [id](const MediaOffer& item) { return item.id == id; });
  if (offer == offers.end()) return;
  logInfo("stream", "%s ended after %lu KB: %s", offer->path.c_str(), static_cast<unsigned long>(offer->sentBytes / 1024), link::textOf(why));
  server.drop(id);
  offers.erase(offer);
  if (offers.empty() && isOpen()) linger.set(lingerMs);
  const std::vector<Waiting> left = waiting;
  std::erase_if(waiting, [id](const Waiting& item) { return item.offer == id; });
  const bool hasReason = why == Status::WifiUnavailable && wifi.lastTrouble() != WifiTrouble::None;
  for (const Waiting& item : left) {
    if (item.offer == id) desk.fail(item.ticket, why == Status::Ok ? Status::Cancelled : why, hasReason ? textOf(wifi.lastTrouble()) : "");
  }
  desk.announce(link::ServiceId::Streaming, link::streamClosed, [&](link::ByteWriter& out) { out.u32(id).u8(static_cast<uint8_t>(why)); });
}

void StreamService::closeAll(Status why) {
  while (!offers.empty()) end(offers.back().id, why);
  linger.clear();
  keepNetwork();
}

void StreamService::closeThoseOf(const PeerAddress& owner) {
  for (size_t index = offers.size(); index-- > 0;) {
    if (offers[index].owner == owner) end(offers[index].id, Status::PermissionDenied);
  }
}

uint32_t StreamService::work() {
  if (!isStreaming()) return UINT32_MAX;
  const Config& config = settings.get();
  if (!config.wifiIsOn || !config.streamingIsOn) closeAll(Status::WifiUnavailable);
  for (size_t index = offers.size(); index-- > 0;) {
    if (!offers[index].unused.isAhead()) end(offers[index].id, Status::TimedOut);
  }
  keepNetwork();
  if (!waiting.empty() && !progress.isAhead()) {
    progress.set(progressEveryMs);
    for (const Waiting& item : waiting) {
      desk.progress(item.ticket, 0, 0);
      if (const MediaOffer* offer = find(item.offer)) touch(offer->owner);
    }
  }
  return isOpen() ? server.work(config.streamIdleSeconds * 1000) : networkTurnMs;
}

void StreamService::keepNetwork() {
  if (network == Network::Own) {
    const bool isHosting = wifi.state() == WifiManager::State::Hosting;
    if (isOpen() && !isHosting) {  // Somebody has switched it off.
      server.close();
      closeAll(Status::WifiUnavailable);
    } else if (!isWanted() && isHosting) {
      server.close();
      wifi.stop();
      password.clear();
    } else if (!offers.empty() && !isOpen() && !wifi.isScanningForSomebody()) {
      hostNetwork();
    }
    return;
  }
  if (!isDue() || wifi.isBusy()) return;  // Once the server is online, the network task takes over.
  if (hasAskedForNetwork) {  // In vain.
    hasAskedForNetwork = false;
    return closeAll(Status::WifiUnavailable);
  }
  hasAskedForNetwork = true;
  wifi.start(true);
}

void StreamService::hostNetwork() {
  const std::string name = "Media-" + randomText(6, hexDigits);
  password = randomText(20, clearLetters);
  if (!wifi.host(name, password) || !server.open()) {
    wifi.stop();
    return closeAll(Status::WifiUnavailable);
  }
  opened();
}

void StreamService::opened() {
  if (systemfacts::freeMemory() < memoryReserve) {
    logWarning("stream", "not enough memory is left beside Wi-Fi");
    server.close();
    return closeAll(Status::WifiUnavailable);
  }
  hasAskedForNetwork = false;
  for (const Waiting& item : std::exchange(waiting, {})) {
    MediaOffer* offer = find(item.offer);
    if (!offer) continue;
    offer->isKnown = true;
    offer->unused.set(settings.get().streamIdleSeconds * 1000);
    desk.answer(item.ticket, Status::Ok, [&](link::ByteWriter& out) { describe(*offer, out); });
  }
}

// ---- In a saved network ----

void StreamService::start() {
  if (server.open()) opened();
}

NetworkTask::State StreamService::state() {
  if (network != Network::Shared || !isWanted()) return State::Done;
  return isOpen() ? State::Working : State::Failed;
}

void StreamService::stop() {
  if (network == Network::Shared) server.close();
}

}  // namespace cyborg
