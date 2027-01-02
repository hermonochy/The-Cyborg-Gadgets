#pragma once

#include "StreamLink.h"

namespace cyborg {

// For a program that has joined the network before it starts a stream.
class TcpLink : public StreamLink {
 public:
  ~TcpLink() override { close(); }
  bool join(const std::string&, const std::string&) override { return true; }
  bool connect(const std::string& host, uint16_t port, uint32_t withinMs) override;
  bool send(const void* data, size_t length, uint32_t withinMs) override;
  int receive(void* target, size_t room, uint32_t waitMs) override;
  void close() override;
  uint32_t nowMs() const override;
  void rest(uint32_t ms) override;

 private:
  bool waitFor(bool isForSending, uint32_t longestMs) const;
  int handle = -1;
};

}  // namespace cyborg
