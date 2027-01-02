#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace cyborg {

using Digest = std::array<uint8_t, 32>;

class Sha256 {
 public:
  void add(const void* data, size_t length);
  void add(std::string_view text) { add(text.data(), text.size()); }
  Digest finish();

 private:
  void absorb(const uint8_t* block);

  std::array<uint32_t, 8> state{0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  std::array<uint8_t, 64> pending{};
  uint64_t total = 0;
};

// A keyed digest: without the key nobody can tell which message it belongs to (HMAC).
Digest signedDigest(std::string_view key, std::string_view message);
// Slow on purpose, so that trying all short secrets takes long (PBKDF2).
Digest slowDigest(std::string_view secret, std::string_view salt, int rounds);
// Takes the same time wherever the first difference is.
bool isSame(const Digest& a, const Digest& b);

}  // namespace cyborg
