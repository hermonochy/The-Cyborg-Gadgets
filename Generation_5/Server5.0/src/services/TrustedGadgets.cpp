#include "TrustedGadgets.h"

#include <algorithm>

#include "../core/Log.h"
#include "../core/Platform.h"
#include "../link/Bytes.h"

namespace cyborg {

namespace {

constexpr int mostFailures = 3;
constexpr uint32_t visitsNotedEverySeconds = 86'400;  // Writing the flash at each visit would wear it out.
constexpr size_t longestName = 24;

const char* keyOf(uint8_t id, char* buffer) {
  buffer[0] = 'g';
  buffer[1] = static_cast<char>('A' + id);
  buffer[2] = '\0';
  return buffer;
}

void addBytes(link::ByteWriter& out, const std::vector<uint8_t>& bytes) { out.u8(static_cast<uint8_t>(bytes.size())).bytes(bytes.data(), bytes.size()); }

std::vector<uint8_t> takeBytes(link::ByteReader& in) {
  const std::string_view text = in.text();
  return {text.begin(), text.end()};
}

}  // namespace

void TrustedGadgets::load() {
  const std::lock_guard<std::mutex> lock(guard);
  gadgets.clear();
  char key[4];
  for (uint8_t id = 0; id < most; ++id) {
    const std::vector<uint8_t> record = store.bytes(keyOf(id, key));
    if (record.empty()) continue;
    link::ByteReader in(record.data(), record.size());
    TrustedGadget gadget;
    gadget.id = id;
    gadget.access = static_cast<link::Access>(in.u8());
    gadget.peer.type = in.u8();
    if (const uint8_t* bytes = in.take(6)) std::copy_n(bytes, 6, gadget.peer.bytes.begin());
    gadget.lastSeenUtc = in.u32();
    gadget.name = in.text();
    gadget.kind = in.text();
    gadget.ourKeys = takeBytes(in);
    gadget.theirKeys = takeBytes(in);
    if (in.ok()) gadgets.push_back(std::move(gadget));
  }
  pairingCode = store.number("code").value_or(0);
  if (pairingCode < 100'000 || pairingCode > 999'999) {
    uint32_t value = 0;
    fillRandom(&value, sizeof(value));
    pairingCode = 100'000 + value % 900'000;
    store.putNumber("code", pairingCode);
  }
}

void TrustedGadgets::save(const TrustedGadget& gadget) {
  uint8_t record[400];
  link::ByteWriter out(record, sizeof(record));
  out.u8(static_cast<uint8_t>(gadget.access)).u8(gadget.peer.type).bytes(gadget.peer.bytes.data(), 6).u32(gadget.lastSeenUtc).text(gadget.name).text(gadget.kind);
  addBytes(out, gadget.ourKeys);
  addBytes(out, gadget.theirKeys);
  char key[4];
  if (!out.ok() || !store.putBytes(keyOf(gadget.id, key), record, out.size())) logError("trust", "a gadget could not be saved");
}

TrustedGadget* TrustedGadgets::find(const PeerAddress& peer) {
  const auto found = std::find_if(gadgets.begin(), gadgets.end(), [&](const TrustedGadget& gadget) { return gadget.peer == peer; });
  return found == gadgets.end() ? nullptr : &*found;
}

const TrustedGadget* TrustedGadgets::find(const PeerAddress& peer) const { return const_cast<TrustedGadgets*>(this)->find(peer); }

std::vector<TrustedGadget> TrustedGadgets::all() const {
  const std::lock_guard<std::mutex> lock(guard);
  return gadgets;
}

int TrustedGadgets::count() const {
  const std::lock_guard<std::mutex> lock(guard);
  return static_cast<int>(gadgets.size());
}

bool TrustedGadgets::hasRoomFor(const PeerAddress& peer) const {
  const std::lock_guard<std::mutex> lock(guard);
  return find(peer) || gadgets.size() < most;
}

link::Access TrustedGadgets::accessOf(const PeerAddress& peer) const {
  const std::lock_guard<std::mutex> lock(guard);
  const TrustedGadget* gadget = find(peer);
  return gadget && !gadget->theirKeys.empty() ? gadget->access : link::Access::Visitor;
}

bool TrustedGadgets::keepKeys(Side side, const PeerAddress& peer, const void* keys, size_t length) {
  const std::lock_guard<std::mutex> lock(guard);
  TrustedGadget* gadget = find(peer);
  if (!gadget) {
    uint8_t id = 0;
    while (id < most && std::any_of(gadgets.begin(), gadgets.end(), [id](const TrustedGadget& item) { return item.id == id; })) ++id;
    if (id == most) {
      logWarning("trust", "no room for another gadget; forget one first");
      return false;
    }
    TrustedGadget fresh;
    fresh.id = id;
    fresh.peer = peer;
    const bool hasOwner = std::any_of(gadgets.begin(), gadgets.end(), [](const TrustedGadget& item) { return item.access == link::Access::Owner; });
    fresh.access = hasOwner ? link::Access::Gadget : link::Access::Owner;
    gadgets.push_back(std::move(fresh));
    gadget = &gadgets.back();
    logInfo("trust", "new gadget %s, %s", peer.text().c_str(), hasOwner ? "trusted" : "owner");
  }
  const uint8_t* bytes = static_cast<const uint8_t*>(keys);
  (side == Side::Ours ? gadget->ourKeys : gadget->theirKeys).assign(bytes, bytes + length);
  save(*gadget);
  failures = 0;
  return true;
}

std::vector<uint8_t> TrustedGadgets::keys(Side side, const PeerAddress& peer) const {
  const std::lock_guard<std::mutex> lock(guard);
  const TrustedGadget* gadget = find(peer);
  if (!gadget) return {};
  return side == Side::Ours ? gadget->ourKeys : gadget->theirKeys;
}

std::vector<uint8_t> TrustedGadgets::keysAt(Side side, int index) const {
  const std::lock_guard<std::mutex> lock(guard);
  if (index < 0 || index >= static_cast<int>(gadgets.size())) return {};
  const TrustedGadget& gadget = gadgets[static_cast<size_t>(index)];
  return side == Side::Ours ? gadget.ourKeys : gadget.theirKeys;
}

void TrustedGadgets::dropKeys(Side side, const PeerAddress& peer) {
  // The stack does this when a gadget pairs anew. What the gadget may do is not the stack's to decide.
  const std::lock_guard<std::mutex> lock(guard);
  TrustedGadget* gadget = find(peer);
  if (!gadget) return;
  (side == Side::Ours ? gadget->ourKeys : gadget->theirKeys).clear();
  save(*gadget);
}

void TrustedGadgets::noteVisit(const PeerAddress& peer, const std::string& name, const std::string& kind, uint32_t nowUtc) {
  const std::lock_guard<std::mutex> lock(guard);
  TrustedGadget* gadget = find(peer);
  if (!gadget) return;
  const std::string shortName = name.substr(0, longestName), shortKind = kind.substr(0, longestName);
  const bool isNews = gadget->name != shortName || gadget->kind != shortKind || (nowUtc != 0 && nowUtc - gadget->lastSeenUtc > visitsNotedEverySeconds);
  if (nowUtc != 0) gadget->lastSeenUtc = nowUtc;
  gadget->name = shortName;
  gadget->kind = shortKind;
  if (isNews) save(*gadget);
}

link::Status TrustedGadgets::setAccess(uint8_t id, link::Access access) {
  const std::lock_guard<std::mutex> lock(guard);
  const auto found = std::find_if(gadgets.begin(), gadgets.end(), [id](const TrustedGadget& gadget) { return gadget.id == id; });
  if (found == gadgets.end()) return link::Status::NotFound;
  if (access != link::Access::Gadget && access != link::Access::Owner) return link::Status::InvalidRequest;
  found->access = access;
  save(*found);
  return link::Status::Ok;
}

link::Status TrustedGadgets::forget(uint8_t id, PeerAddress* peer) {
  const std::lock_guard<std::mutex> lock(guard);
  const auto found = std::find_if(gadgets.begin(), gadgets.end(), [id](const TrustedGadget& gadget) { return gadget.id == id; });
  if (found == gadgets.end()) return link::Status::NotFound;
  if (peer) *peer = found->peer;
  char key[4];
  store.remove(keyOf(id, key));
  gadgets.erase(found);
  return link::Status::Ok;
}

void TrustedGadgets::clear() {
  const std::lock_guard<std::mutex> lock(guard);
  char key[4];
  for (uint8_t id = 0; id < most; ++id) store.remove(keyOf(id, key));
  gadgets.clear();
}

bool TrustedGadgets::mayPair() const {
  const std::lock_guard<std::mutex> lock(guard);
  if (failures >= mostFailures) return false;
  return gadgets.empty() || window.isAhead();
}

void TrustedGadgets::openWindow(uint32_t seconds) {
  const std::lock_guard<std::mutex> lock(guard);
  window.set(seconds * 1000);
  failures = 0;
}

void TrustedGadgets::closeWindow() {
  const std::lock_guard<std::mutex> lock(guard);
  window.clear();
}

uint32_t TrustedGadgets::windowSecondsLeft() const {
  const std::lock_guard<std::mutex> lock(guard);
  return window.isAhead() ? window.leftMs() / 1000 + 1 : 0;
}

void TrustedGadgets::pairingFailed() {
  const std::lock_guard<std::mutex> lock(guard);
  if (++failures == mostFailures) logWarning("trust", "too many failed attempts; hold the button to allow pairing again");
}

bool TrustedGadgets::setCode(uint32_t code) {
  if (code < 100'000 || code > 999'999) return false;
  const std::lock_guard<std::mutex> lock(guard);
  pairingCode = code;
  return store.putNumber("code", code);
}

}  // namespace cyborg
