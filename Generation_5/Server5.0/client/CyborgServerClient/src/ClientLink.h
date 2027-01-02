#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "link/Protocol.h"

namespace cyborg {

struct LinkOptions {
  uint32_t pairingCode = 0;  // Needed for the first time only. The server's owner knows it.
  uint32_t serverId = 0;     // The lower half of its identity, if there are several in reach; 0 takes the nearest.
  uint32_t findMs = 25'000;  // A resting server calls every few seconds only, or every 20 when it sleeps deeply.
};

// Carries frames between a gadget and the server. NimbleLink does it over Bluetooth; tests have their own.
class ClientLink {
 public:
  virtual ~ClientLink() = default;
  virtual link::Status connect(const LinkOptions& options) = 0;  // Finds the server, connects and encrypts.
  virtual void disconnect() = 0;
  virtual bool isConnected() const = 0;
  virtual size_t longestFrame() const = 0;
  virtual bool send(const uint8_t* frame, size_t length) = 0;  // False if there is no room at the moment.
  // The next frame that has arrived; waits for one if there is none. 0 when the time is over.
  virtual size_t receive(uint8_t* frame, size_t room, uint32_t longestWaitMs) = 0;
  virtual uint32_t nowMs() const = 0;
  virtual uint64_t nowUs() const = 0;
};

}  // namespace cyborg
