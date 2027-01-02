#pragma once

#include <cstdint>
#include <functional>

namespace cyborg::names {

enum class Answer : uint8_t {
  Unasked,   // Let the network's own server answer.
  Found,
  Unknown,   // There is no such name.
  Failed,
};

// Puts a function in front of every lookup of a server's name, whichever task it comes from. address is an IPv4 address
// as it is sent. The clock's servers are looked up by other means.
void setResolver(std::function<Answer(const char* name, uint32_t& address)> resolver);

}  // namespace cyborg::names
