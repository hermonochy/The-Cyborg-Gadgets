#include "Sha256.h"

#include <algorithm>
#include <cstring>

namespace cyborg {

namespace {

constexpr uint32_t constants[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74,
    0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d,
    0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e,
    0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5,
    0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

uint32_t turned(uint32_t value, int bits) { return value >> bits | value << (32 - bits); }

std::string_view textOf(const Digest& digest) { return {reinterpret_cast<const char*>(digest.data()), digest.size()}; }

// A digest that has already taken in its key, so that a chain of them does not have to do it again each time.
struct KeyedStart {
  Sha256 inner, outer;

  explicit KeyedStart(std::string_view key) {
    std::array<uint8_t, 64> block{};
    if (key.size() > block.size()) {
      Sha256 shortened;
      shortened.add(key);
      const Digest digest = shortened.finish();
      std::copy(digest.begin(), digest.end(), block.begin());
    } else {
      std::copy(key.begin(), key.end(), block.begin());
    }
    for (uint8_t& byte : block) byte ^= 0x36;
    inner.add(block.data(), block.size());
    for (uint8_t& byte : block) byte ^= 0x36 ^ 0x5C;
    outer.add(block.data(), block.size());
  }

  Digest sign(std::string_view message) const {
    Sha256 first = inner, second = outer;
    first.add(message);
    second.add(textOf(first.finish()));
    return second.finish();
  }
};

}  // namespace

void Sha256::absorb(const uint8_t* block) {
  uint32_t words[64];
  for (int i = 0; i < 16; ++i) words[i] = static_cast<uint32_t>(block[4 * i]) << 24 | static_cast<uint32_t>(block[4 * i + 1]) << 16 | static_cast<uint32_t>(block[4 * i + 2]) << 8 | block[4 * i + 3];
  for (int i = 16; i < 64; ++i) {
    const uint32_t a = words[i - 15], b = words[i - 2];
    words[i] = words[i - 16] + words[i - 7] + (turned(a, 7) ^ turned(a, 18) ^ a >> 3) + (turned(b, 17) ^ turned(b, 19) ^ b >> 10);
  }
  auto [a, b, c, d, e, f, g, h] = state;
  for (int i = 0; i < 64; ++i) {
    const uint32_t first = h + (turned(e, 6) ^ turned(e, 11) ^ turned(e, 25)) + ((e & f) ^ (~e & g)) + constants[i] + words[i];
    const uint32_t second = (turned(a, 2) ^ turned(a, 13) ^ turned(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
    h = g, g = f, f = e, e = d + first, d = c, c = b, b = a, a = first + second;
  }
  const uint32_t results[8] = {a, b, c, d, e, f, g, h};
  for (int i = 0; i < 8; ++i) state[i] += results[i];
}

void Sha256::add(const void* data, size_t length) {
  const auto* bytes = static_cast<const uint8_t*>(data);
  while (length > 0) {
    const size_t held = total % pending.size(), count = std::min(length, pending.size() - held);
    std::memcpy(pending.data() + held, bytes, count);
    total += count;
    bytes += count;
    length -= count;
    if (held + count == pending.size()) absorb(pending.data());
  }
}

Digest Sha256::finish() {
  const uint64_t bits = total * 8;
  const uint8_t end = 0x80, zero = 0;
  add(&end, 1);
  while (total % pending.size() != 56) add(&zero, 1);
  uint8_t length[8];
  for (int i = 0; i < 8; ++i) length[i] = static_cast<uint8_t>(bits >> (56 - 8 * i));
  add(length, sizeof(length));
  Digest digest;
  for (size_t i = 0; i < digest.size(); ++i) digest[i] = static_cast<uint8_t>(state[i / 4] >> (24 - 8 * (i % 4)));
  return digest;
}

Digest signedDigest(std::string_view key, std::string_view message) { return KeyedStart(key).sign(message); }

Digest slowDigest(std::string_view secret, std::string_view salt, int rounds) {
  const KeyedStart start(secret);
  Digest last = start.sign(std::string(salt) + std::string("\0\0\0\1", 4)), sum = last;
  for (int round = 1; round < rounds; ++round) {
    last = start.sign(textOf(last));
    for (size_t i = 0; i < sum.size(); ++i) sum[i] ^= last[i];
  }
  return sum;
}

bool isSame(const Digest& a, const Digest& b) {
  uint8_t difference = 0;
  for (size_t i = 0; i < a.size(); ++i) difference |= a[i] ^ b[i];
  return difference == 0;
}

}  // namespace cyborg
