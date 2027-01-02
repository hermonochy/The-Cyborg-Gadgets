#pragma once

#include <cstddef>
#include <cstdint>

// Network time as in RFC 4330.
namespace cyborg::ntp {

inline constexpr size_t packetSize = 48;
inline constexpr uint16_t port = 123;

// nonce stands where a sending time would. The answer has to repeat it, so nobody can answer who has not seen the
// question, and the question does not tell what the server's clock says.
size_t makeRequest(uint8_t* packet, uint64_t nonce);

enum class Verdict : uint8_t { Good, Invalid, Unwilling };  // Unwilling: the server asks to be left alone.

// sentUs and receivedUs are on the server's own clock, whatever that shows. On success, offsetUs is what has to be added
// to that clock and delayUs how long question and answer were under way.
Verdict readAnswer(const uint8_t* packet, size_t length, uint64_t nonce, int64_t sentUs, int64_t receivedUs, int64_t& offsetUs, int64_t& delayUs);

}  // namespace cyborg::ntp
