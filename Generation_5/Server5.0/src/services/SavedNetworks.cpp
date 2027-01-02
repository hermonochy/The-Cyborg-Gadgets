#include "SavedNetworks.h"

#include <algorithm>

#include "../core/Platform.h"
#include "../link/Bytes.h"
#include "../core/Retained.h"
#include "../core/Sha256.h"

namespace cyborg {

namespace {

constexpr size_t longestName = 32, longestPassword = 64;

const char* keyOf(uint8_t place, char* buffer) {
  buffer[0] = 'n';
  buffer[1] = static_cast<char>('0' + place);
  buffer[2] = '\0';
  return buffer;
}

RadioAddress made(const uint8_t* bytes) {
  RadioAddress address;
  std::copy_n(bytes, address.size(), address.begin());
  address[0] = static_cast<uint8_t>((address[0] & 0xFC) | 0x02);  // Locally administered, for one device.
  return address;
}

void forgive(uint8_t place) {
  Retained& kept = retained();
  kept.networkTrouble[place] = kept.networkStrikes[place] = 0;
  kept.networkHeldUntilUs[place] = 0;
}

}  // namespace

void SavedNetworks::load() {
  networks.clear();
  char key[4];
  for (uint8_t place = 0; place < most; ++place) {
    const std::vector<uint8_t> record = store.bytes(keyOf(place, key));
    if (record.empty()) continue;
    link::ByteReader in(record.data(), record.size());
    SavedNetwork network;
    network.place = place;
    network.name = in.text();
    network.password = in.text();
    network.priority = in.i8();
    network.addressRule = static_cast<AddressRule>(in.u8());
    network.isHidden = in.u8() != 0;
    if (in.ok()) networks.push_back(std::move(network));
  }
  const std::vector<uint8_t> kept = store.bytes("secret");
  secret.assign(kept.begin(), kept.end());
  if (secret.size() != 32) {
    secret.assign(32, '\0');
    fillRandom(secret.data(), secret.size());
    store.putBytes("secret", secret.data(), secret.size());
  }
}

const SavedNetwork* SavedNetworks::find(std::string_view name) const {
  const auto found = std::find_if(networks.begin(), networks.end(), [name](const SavedNetwork& network) { return network.name == name; });
  return found == networks.end() ? nullptr : &*found;
}

link::Status SavedNetworks::save(SavedNetwork network, bool hasPassword) {
  const bool isKeyLength = network.password.empty() || (network.password.size() >= 8 && network.password.size() <= longestPassword);
  if (network.name.empty() || network.name.size() > longestName || !isKeyLength) return link::Status::InvalidRequest;
  if (network.addressRule > AddressRule::EveryTime && network.addressRule != AddressRule::AsInSettings) return link::Status::InvalidRequest;
  auto known = std::find_if(networks.begin(), networks.end(), [&](const SavedNetwork& item) { return item.name == network.name; });
  if (known != networks.end()) {
    network.place = known->place;
    if (!hasPassword) network.password = known->password;
    *known = network;
  } else {
    network.place = 0;
    while (network.place < most && std::any_of(networks.begin(), networks.end(), [&](const SavedNetwork& item) { return item.place == network.place; })) ++network.place;
    if (network.place == most) return link::Status::TooLarge;
    networks.push_back(network);
  }
  forgive(network.place);
  uint8_t record[128];
  link::ByteWriter out(record, sizeof(record));
  out.text(network.name).text(network.password).i8(network.priority).u8(static_cast<uint8_t>(network.addressRule)).u8(network.isHidden);
  char key[4];
  return store.putBytes(keyOf(network.place, key), record, out.size()) ? link::Status::Ok : link::Status::InternalError;
}

link::Status SavedNetworks::remove(std::string_view name) {
  const auto found = std::find_if(networks.begin(), networks.end(), [name](const SavedNetwork& network) { return network.name == name; });
  if (found == networks.end()) return link::Status::NotFound;
  char key[4];
  store.remove(keyOf(found->place, key));
  forgive(found->place);
  networks.erase(found);
  return link::Status::Ok;
}

RadioAddress SavedNetworks::randomAddress() {
  uint8_t bytes[6];
  fillRandom(bytes, sizeof(bytes));
  return made(bytes);
}

RadioAddress SavedNetworks::addressFor(const SavedNetwork& network, AddressRule usual, uint32_t day) const {
  const AddressRule rule = network.addressRule == AddressRule::AsInSettings ? usual : network.addressRule;
  if (rule == AddressRule::Factory) return {};
  // Without the date nobody can say whether a new day has begun, so the network gets one of its own for now.
  if (rule == AddressRule::EveryTime || (rule == AddressRule::Daily && day == 0)) return randomAddress();
  const std::string purpose = (rule == AddressRule::Daily ? "day " + std::to_string(day) + " " : "network ") + network.name;
  return made(signedDigest(secret, purpose).data());
}

}  // namespace cyborg
