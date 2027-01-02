#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace cyborg {

// One question to a server on the internet and its answer, without waiting for either.
class UdpQuery {
 public:
  using Answer = std::function<void(const uint8_t* data, size_t length)>;  // Called on the network task.

  ~UdpQuery() { stop(); }
  // makeRequest is called at the moment of sending and returns the length.
  bool start(const std::string& host, uint16_t port, std::function<size_t(uint8_t* buffer, size_t room)> makeRequest, Answer answer);
  void stop();

 private:
  void* state = nullptr;
};

}  // namespace cyborg
