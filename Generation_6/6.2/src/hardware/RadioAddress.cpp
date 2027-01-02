#include "RadioAddress.h"

#include <cstdio>
#include <cstdlib>

#include "../core/Sha256.h"
#include "SystemInfo.h"

namespace cyborg {

namespace {

RadioAddress marked(RadioAddress address) {
  address.bytes[0] = static_cast<uint8_t>((address.bytes[0] & 0xFC) | 0x02);
  return address;
}

}  // namespace

std::string RadioAddress::text() const {
  char buffer[18];
  std::snprintf(buffer, sizeof(buffer), "%02X:%02X:%02X:%02X:%02X:%02X", bytes[0], bytes[1], bytes[2], bytes[3], bytes[4], bytes[5]);
  return buffer;
}

RadioAddress randomRadioAddress() {
  RadioAddress address;
  systeminfo::fillRandom(address.bytes.data(), address.bytes.size());
  return marked(address);
}

RadioAddress derivedRadioAddress(std::string_view secret, std::string_view purpose) {
  const Digest digest = signedDigest(secret, purpose);
  RadioAddress address;
  for (size_t index = 0; index < address.bytes.size(); ++index) address.bytes[index] = digest[index];
  return marked(address);
}

bool isMadeUp(const std::string& address) { return (std::strtoul(address.substr(0, 2).c_str(), nullptr, 16) & 2) != 0; }

}  // namespace cyborg
