#include "PdfCipher.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

#include "PdfFile.h"

namespace cyborg::pdf {

std::string md5(std::string_view data) {
  static constexpr uint8_t turns[4][4] = {{7, 12, 17, 22}, {5, 9, 14, 20}, {4, 11, 16, 23}, {6, 10, 15, 21}};
  static const std::array<uint32_t, 64> sines = [] {
    std::array<uint32_t, 64> list{};
    for (size_t index = 0; index < 64; ++index) list[index] = static_cast<uint32_t>(std::floor(std::abs(std::sin(static_cast<double>(index + 1))) * 4294967296.0));
    return list;
  }();
  std::string padded(data);
  padded += '\x80';
  while (padded.size() % 64 != 56) padded += '\0';
  const uint64_t bits = static_cast<uint64_t>(data.size()) * 8;
  for (int index = 0; index < 8; ++index) padded += static_cast<char>(bits >> (8 * index));
  uint32_t state[4] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476};
  for (size_t block = 0; block < padded.size(); block += 64) {
    uint32_t words[16];
    for (size_t index = 0; index < 16; ++index) {
      const auto* at = reinterpret_cast<const uint8_t*>(padded.data()) + block + index * 4;
      words[index] = static_cast<uint32_t>(at[0]) | static_cast<uint32_t>(at[1]) << 8 | static_cast<uint32_t>(at[2]) << 16 | static_cast<uint32_t>(at[3]) << 24;
    }
    uint32_t a = state[0], b = state[1], c = state[2], d = state[3];
    for (uint32_t step = 0; step < 64; ++step) {
      const uint32_t round = step / 16;
      const uint32_t mixed = round == 0 ? (b & c) | (~b & d) : round == 1 ? (d & b) | (~d & c) : round == 2 ? b ^ c ^ d : c ^ (b | ~d);
      const uint32_t word = round == 0 ? step : round == 1 ? (5 * step + 1) % 16 : round == 2 ? (3 * step + 5) % 16 : (7 * step) % 16;
      const uint32_t sum = a + mixed + sines[step] + words[word];
      const uint8_t turn = turns[round][step % 4];
      a = d;
      d = c;
      c = b;
      b += sum << turn | sum >> (32 - turn);
    }
    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
  }
  std::string result;
  for (const uint32_t word : state) {
    for (int index = 0; index < 4; ++index) result += static_cast<char>(word >> (8 * index));
  }
  return result;
}

namespace {

class Rc4 : public StreamUnlocker {
 public:
  explicit Rc4(std::string_view key) {
    for (size_t index = 0; index < 256; ++index) box[index] = static_cast<uint8_t>(index);
    uint8_t other = 0;
    for (size_t index = 0; index < 256 && !key.empty(); ++index) {
      other = static_cast<uint8_t>(other + box[index] + static_cast<uint8_t>(key[index % key.size()]));
      std::swap(box[index], box[other]);
    }
  }
  size_t run(uint8_t* data, size_t length, bool) override {
    for (size_t index = 0; index < length; ++index) {
      second = static_cast<uint8_t>(second + box[++first]);
      std::swap(box[first], box[second]);
      data[index] ^= box[static_cast<uint8_t>(box[first] + box[second])];
    }
    return length;
  }

 private:
  uint8_t box[256];
  uint8_t first = 0, second = 0;
};

uint8_t twice(uint8_t value) { return static_cast<uint8_t>(value << 1 ^ (value & 0x80 ? 0x1B : 0)); }
uint8_t times(uint8_t value, int factor) {
  uint8_t result = 0;
  for (; factor > 0; factor >>= 1, value = twice(value)) {
    if (factor & 1) result ^= value;
  }
  return result;
}

struct AesTables {
  uint8_t forward[256], back[256];
  AesTables() {
    uint8_t p = 1, q = 1;
    do {
      p = static_cast<uint8_t>(p ^ twice(p));
      q ^= static_cast<uint8_t>(q << 1);
      q ^= static_cast<uint8_t>(q << 2);
      q ^= static_cast<uint8_t>(q << 4);
      if (q & 0x80) q ^= 0x09;
      const auto turn = [q](int bits) { return static_cast<uint8_t>(q << bits | q >> (8 - bits)); };
      forward[p] = static_cast<uint8_t>(q ^ turn(1) ^ turn(2) ^ turn(3) ^ turn(4) ^ 0x63);
    } while (p != 1);
    forward[0] = 0x63;
    for (int index = 0; index < 256; ++index) back[forward[index]] = static_cast<uint8_t>(index);
  }
};

// Data starts with a block of its own randomness and ends with padding.
class AesChain : public StreamUnlocker {
 public:
  explicit AesChain(std::string_view key) : rounds(static_cast<int>(key.size() / 4) + 6) {
    const size_t words = key.size() / 4;
    std::memcpy(schedule, key.data(), key.size());
    uint8_t constant = 1;
    for (size_t word = words; word < static_cast<size_t>(rounds + 1) * 4; ++word) {
      uint8_t part[4];
      std::memcpy(part, schedule + (word - 1) * 4, 4);
      if (word % words == 0) {
        const uint8_t first = part[0];
        part[0] = static_cast<uint8_t>(tables().forward[part[1]] ^ constant);
        part[1] = tables().forward[part[2]];
        part[2] = tables().forward[part[3]];
        part[3] = tables().forward[first];
        constant = twice(constant);
      } else if (words > 6 && word % words == 4) {
        for (uint8_t& byte : part) byte = tables().forward[byte];
      }
      for (size_t index = 0; index < 4; ++index) schedule[word * 4 + index] = static_cast<uint8_t>(schedule[(word - words) * 4 + index] ^ part[index]);
    }
  }
  size_t run(uint8_t* data, size_t length, bool isLast) override {
    size_t written = 0;
    for (size_t index = 0; index < length; ++index) {
      block[filled++] = data[index];
      if (filled < 16) continue;
      filled = 0;
      if (!hasStart) {
        hasStart = true;
        std::memcpy(before, block, 16);
        continue;
      }
      // One block is always held back, because the last one says how much of it counts.
      if (hasHeld) std::memcpy(data + written, held, 16), written += 16;
      uint8_t plain[16];
      unlockBlock(block, plain);
      for (size_t byte = 0; byte < 16; ++byte) held[byte] = static_cast<uint8_t>(plain[byte] ^ before[byte]);
      hasHeld = true;
      std::memcpy(before, block, 16);
    }
    if (isLast && hasHeld) {
      const size_t padding = held[15] >= 1 && held[15] <= 16 ? held[15] : 0;
      std::memcpy(data + written, held, 16 - padding);
      written += 16 - padding;
      hasHeld = false;
    }
    return written;
  }

 private:
  static const AesTables& tables() {
    static const AesTables made;
    return made;
  }
  void unlockBlock(const uint8_t* in, uint8_t* out) const {
    uint8_t state[16];
    for (size_t index = 0; index < 16; ++index) state[index] = static_cast<uint8_t>(in[index] ^ schedule[static_cast<size_t>(rounds) * 16 + index]);
    for (int round = rounds - 1; round >= 0; --round) {
      uint8_t moved[16];
      for (size_t column = 0; column < 4; ++column) {
        for (size_t row = 0; row < 4; ++row) moved[((column + row) % 4) * 4 + row] = tables().back[state[column * 4 + row]];
      }
      for (size_t index = 0; index < 16; ++index) moved[index] ^= schedule[static_cast<size_t>(round) * 16 + index];
      if (round == 0) {
        std::memcpy(state, moved, 16);
        break;
      }
      for (size_t column = 0; column < 4; ++column) {
        const uint8_t* a = moved + column * 4;
        for (size_t row = 0; row < 4; ++row) state[column * 4 + row] = static_cast<uint8_t>(times(a[row], 14) ^ times(a[(row + 1) % 4], 11) ^ times(a[(row + 2) % 4], 13) ^ times(a[(row + 3) % 4], 9));
      }
    }
    std::memcpy(out, state, 16);
  }

  int rounds;
  uint8_t schedule[240];
  uint8_t block[16], before[16] = {}, held[16] = {};
  size_t filled = 0;
  bool hasStart = false, hasHeld = false;
};

constexpr uint8_t padding[33] = "\x28\xBF\x4E\x5E\x4E\x75\x8A\x41\x64\x00\x4E\x56\xFF\xFA\x01\x08\x2E\x2E\x00\xB6\xD0\x68\x3E\x80\x2F\x0C\xA9\xFE\x64\x53\x69\x7A";

}  // namespace

std::unique_ptr<StreamUnlocker> makeStreamUnlocker(bool usesAes, const std::string& key) {
  if (usesAes) return std::make_unique<AesChain>(key);
  return std::make_unique<Rc4>(key);
}

std::string objectKey(const std::string& fileKey, uint32_t object, uint16_t generation, bool usesAes) {
  std::string mixed = fileKey;
  for (const uint32_t part : {object & 255u, object >> 8 & 255u, object >> 16 & 255u, static_cast<uint32_t>(generation & 255), static_cast<uint32_t>(generation >> 8)}) mixed += static_cast<char>(part);
  if (usesAes) mixed += "sAlT";
  return md5(mixed).substr(0, std::min<size_t>(fileKey.size() + 5, 16));
}

std::string keyWithoutPassword(File& file, const Value& rules, std::string_view fileIdentifier, bool& usesAes) {
  if (!file.get(rules, "Filter").isName("Standard")) return "";
  const int version = file.get(rules, "V").toInt(), revision = file.get(rules, "R").toInt();
  if (version < 1 || version > 4 || revision < 2 || revision > 4) return "";
  size_t bytes = version == 1 ? 5 : static_cast<size_t>(std::clamp(file.get(rules, "Length").toInt(40), 40, 128)) / 8;
  if (version == 4) {
    const Value method = file.get(file.get(rules, "CF"), file.get(rules, "StmF").text());
    const Value name = file.get(method, "CFM");
    if (name.isName("AESV2")) usesAes = true;
    else if (!name.isName("V2")) return "";
    bytes = 16;
  }
  const Value owner = file.get(rules, "O"), user = file.get(rules, "U");
  if (owner.text().size() < 32 || user.text().size() < 32) return "";
  const std::string_view pad(reinterpret_cast<const char*>(padding), 32);
  std::string mixed(pad);
  mixed += owner.text().substr(0, 32);
  // The permissions are a number of 32 bits that some write without its sign.
  const Value permissions = file.get(rules, "P");
  const auto bits = permissions.kind() == Kind::Real ? static_cast<uint32_t>(static_cast<int64_t>(permissions.toFloat())) : static_cast<uint32_t>(permissions.toInt());
  for (int index = 0; index < 4; ++index) mixed += static_cast<char>(bits >> (8 * index));
  mixed += fileIdentifier;
  if (revision >= 4 && !file.get(rules, "EncryptMetadata").toBool(true)) mixed += "\xFF\xFF\xFF\xFF";
  std::string key = md5(mixed).substr(0, bytes);
  if (revision >= 3) {
    for (int round = 0; round < 50; ++round) key = md5(key).substr(0, bytes);
  }
  // The file says what the key should make of something known.
  std::string proof = revision == 2 ? std::string(pad) : md5(std::string(pad) + std::string(fileIdentifier));
  for (int round = 0; round < (revision == 2 ? 1 : 20); ++round) {
    std::string turned = key;
    for (char& c : turned) c = static_cast<char>(c ^ round);
    Rc4(turned).run(reinterpret_cast<uint8_t*>(proof.data()), proof.size(), true);
  }
  return user.text().substr(0, revision == 2 ? 32 : 16) == std::string_view(proof).substr(0, revision == 2 ? 32 : 16) ? key : "";
}

}  // namespace cyborg::pdf
