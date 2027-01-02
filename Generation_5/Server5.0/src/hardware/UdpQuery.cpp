#include "UdpQuery.h"

#include <lwip/dns.h>
#include <lwip/priv/tcpip_priv.h>
#include <lwip/tcpip.h>
#include <lwip/udp.h>

namespace cyborg {

namespace {

// Lives until the last of its owner and the name lookup lets go of it. All of it is touched only on the network task or
// while its lock is held.
struct Exchange {
  udp_pcb* socket = nullptr;
  uint16_t port = 0;
  std::function<size_t(uint8_t*, size_t)> makeRequest;
  UdpQuery::Answer answer;
  bool isLookingUp = false, isAbandoned = false;
};

class Locked {
 public:
  Locked() { LOCK_TCPIP_CORE(); }
  ~Locked() { UNLOCK_TCPIP_CORE(); }
};

void send(Exchange* exchange, const ip_addr_t* address) {
  exchange->socket = udp_new_ip_type(IPADDR_TYPE_ANY);
  if (!exchange->socket) return;
  udp_recv(
      exchange->socket,
      [](void* self, udp_pcb*, pbuf* packet, const ip_addr_t*, uint16_t) {
        uint8_t data[128];
        const size_t length = pbuf_copy_partial(packet, data, sizeof(data), 0);
        pbuf_free(packet);
        static_cast<Exchange*>(self)->answer(data, length);
      },
      exchange);
  if (udp_connect(exchange->socket, address, exchange->port) != ERR_OK) return;  // Others cannot answer then.
  uint8_t request[128];
  const size_t length = exchange->makeRequest(request, sizeof(request));
  pbuf* packet = pbuf_alloc(PBUF_TRANSPORT, static_cast<uint16_t>(length), PBUF_RAM);
  if (!packet) return;
  pbuf_take(packet, request, static_cast<uint16_t>(length));
  udp_send(exchange->socket, packet);
  pbuf_free(packet);
}

}  // namespace

bool UdpQuery::start(const std::string& host, uint16_t port, std::function<size_t(uint8_t*, size_t)> makeRequest, Answer answer) {
  stop();
  auto* exchange = new Exchange;
  exchange->port = port;
  exchange->makeRequest = std::move(makeRequest);
  exchange->answer = std::move(answer);
  state = exchange;
  const Locked lock;
  ip_addr_t address;
  const err_t result = dns_gethostbyname(
      host.c_str(), &address,
      [](const char*, const ip_addr_t* found, void* self) {
        auto* waiting = static_cast<Exchange*>(self);
        waiting->isLookingUp = false;
        if (waiting->isAbandoned) {
          delete waiting;
        } else if (found) {
          send(waiting, found);
        }
      },
      exchange);
  if (result == ERR_OK) send(exchange, &address);
  exchange->isLookingUp = result == ERR_INPROGRESS;
  return result == ERR_OK || result == ERR_INPROGRESS;
}

void UdpQuery::stop() {
  auto* exchange = static_cast<Exchange*>(state);
  state = nullptr;
  if (!exchange) return;
  const Locked lock;
  if (exchange->socket) udp_remove(exchange->socket);
  exchange->socket = nullptr;
  exchange->isAbandoned = true;
  if (!exchange->isLookingUp) delete exchange;
}

}  // namespace cyborg
