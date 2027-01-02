#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace cyborg {

// What MediaStream needs of a network. WifiLink has all of it. TcpLink leaves joining to a program that looks after its
// Wi-Fi itself. Tests have their own.
class StreamLink {
 public:
  static constexpr int broken = -1;

  virtual ~StreamLink() = default;
  // Waits until the gadget is in the network. At once, if it is there already.
  virtual bool join(const std::string& network, const std::string& password) = 0;
  // One connection at a time.
  virtual bool connect(const std::string& host, uint16_t port, uint32_t withinMs) = 0;
  virtual bool send(const void* data, size_t length, uint32_t withinMs) = 0;
  virtual int receive(void* target, size_t room, uint32_t waitMs) = 0;  // Bytes, 0 if none came, or broken.
  virtual void close() = 0;
  virtual uint32_t nowMs() const = 0;
  virtual void rest(uint32_t ms) = 0;
};

}  // namespace cyborg
