#include "NtpPacket.h"

#include <cstring>

namespace cyborg::ntp {

namespace {

constexpr uint64_t secondsTo1970 = 2'208'988'800ULL;  // From 1900.

uint64_t readBig(const uint8_t* bytes, int count) {
  uint64_t value = 0;
  for (int index = 0; index < count; ++index) value = value << 8 | bytes[index];
  return value;
}

int64_t toUnixUs(const uint8_t* bytes) {
  uint64_t seconds = readBig(bytes, 4);
  if (seconds < 0x80000000ULL) seconds += 0x100000000ULL;  // The count starts again in 2036.
  return static_cast<int64_t>((seconds - secondsTo1970) * 1'000'000 + (readBig(bytes + 4, 4) * 1'000'000 >> 32));
}

}  // namespace

size_t makeRequest(uint8_t* packet, uint64_t nonce) {
  std::memset(packet, 0, packetSize);
  packet[0] = 0x23;  // Version 4, client.
  for (int index = 0; index < 8; ++index) packet[40 + index] = static_cast<uint8_t>(nonce >> (56 - 8 * index));
  return packetSize;
}

Verdict readAnswer(const uint8_t* packet, size_t length, uint64_t nonce, int64_t sentUs, int64_t receivedUs, int64_t& offsetUs, int64_t& delayUs) {
  if (length < packetSize || (packet[0] & 7) != 4 || readBig(packet + 24, 8) != nonce) return Verdict::Invalid;
  const uint8_t stratum = packet[1];
  if (stratum == 0) return Verdict::Unwilling;
  const bool isUnsynchronised = packet[0] >> 6 == 3;
  if (isUnsynchronised || stratum > 15 || readBig(packet + 40, 8) == 0) return Verdict::Invalid;
  const int64_t arrived = toUnixUs(packet + 32), left = toUnixUs(packet + 40);
  delayUs = (receivedUs - sentUs) - (left - arrived);
  if (left < arrived || delayUs < 0 || delayUs > 5'000'000) return Verdict::Invalid;
  offsetUs = ((arrived - sentUs) + (left - receivedUs)) / 2;
  return Verdict::Good;
}

}  // namespace cyborg::ntp
