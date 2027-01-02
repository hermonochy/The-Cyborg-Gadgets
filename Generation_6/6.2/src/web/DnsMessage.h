#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace cyborg::web {

struct DnsAnswer {
  enum class Kind : uint8_t { Found, NoSuchName, Refused, Damaged } kind = Kind::Damaged;
  uint32_t address = 0;   // IPv4, in the order in which it is sent.
  uint32_t seconds = 0;   // How long it may be remembered.
};

// A question for the IPv4 address of a name, preceded by its length as TCP wants it. Filled up to a round size, so
// that the length of an encrypted question says nothing about the name. Empty when the name cannot be asked for.
std::string dnsQuestion(std::string_view name, uint16_t number);

// The answer to that question, without the length in front of it. Trusts nothing that it says about itself.
DnsAnswer readDnsAnswer(std::string_view message, std::string_view name, uint16_t number);

// Names that mean something in the local network only, such as "printer" and "nas.local". Asking strangers for them
// would fail and tell them what is there.
bool isLocalName(std::string_view name);

}  // namespace cyborg::web
