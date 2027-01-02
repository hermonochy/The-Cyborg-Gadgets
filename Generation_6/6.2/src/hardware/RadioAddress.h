#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace cyborg {

// The address with which a radio signs everything it sends. All zeros stands for the one from the factory.
struct RadioAddress {
  std::array<uint8_t, 6> bytes{};

  bool isFactory() const { return bytes == std::array<uint8_t, 6>{}; }
  std::string text() const;
  bool operator==(const RadioAddress& other) const { return bytes == other.bytes; }
};

// Both are marked as made up, as the standard asks for, and belong to a single device rather than to a group.
RadioAddress randomRadioAddress();
// Always the same for the same secret and purpose, and of no use to anyone who does not know the secret.
RadioAddress derivedRadioAddress(std::string_view secret, std::string_view purpose);

bool isMadeUp(const std::string& address);  // Whether "02:..." carries the mark of an address that no factory gave out.

}  // namespace cyborg
