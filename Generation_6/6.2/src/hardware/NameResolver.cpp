#include "NameResolver.h"

#include <lwip/api.h>
#include <lwip/err.h>
#include <lwip/ip_addr.h>

#include <utility>

namespace cyborg::names {

static std::function<Answer(const char*, uint32_t&)> installed;

void setResolver(std::function<Answer(const char* name, uint32_t& address)> resolver) { installed = std::move(resolver); }

static int resolve(const char* name, ip_addr_t* target, uint8_t type, err_t* result) {
  ip_addr_t number;
  if (!installed || !name || !target || !result || ipaddr_aton(name, &number)) return 0;
  uint32_t address = 0;
  Answer answer = Answer::Failed;
  try {
    answer = installed(name, address);
  } catch (const std::bad_alloc&) {
  }
  if (answer == Answer::Unasked) return 0;
  if (answer == Answer::Found && type == NETCONN_DNS_IPV6) answer = Answer::Unknown;
  if (answer == Answer::Found) ip_addr_set_ip4_u32_val(*target, address);
  *result = answer == Answer::Found ? ERR_OK : answer == Answer::Unknown ? ERR_VAL : ERR_TIMEOUT;
  return 1;
}

}  // namespace cyborg::names

// The network stack leaves an empty function of this name for others to replace.
extern "C" int lwip_hook_netconn_external_resolve(const char* name, ip_addr_t* address, u8_t type, err_t* result) {
  return cyborg::names::resolve(name, address, type, result);
}
