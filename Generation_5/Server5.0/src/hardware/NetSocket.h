#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>

namespace cyborg {

// One TCP connection. No call waits.
class NetSocket {
 public:
  static constexpr int broken = -1;

  explicit NetSocket(int handle) : handle(handle) {}
  ~NetSocket();  // What has been sent still arrives.
  NetSocket(const NetSocket&) = delete;
  NetSocket& operator=(const NetSocket&) = delete;

  // Both return how many bytes it were, 0 if it is not the time, or broken.
  int receive(void* target, size_t room);
  int send(const void* data, size_t length);

 private:
  int handle;
};

class NetListener {
 public:
  ~NetListener() { close(); }
  bool open(uint16_t port);
  void close();
  bool isOpen() const { return handle >= 0; }
  std::unique_ptr<NetSocket> accept();  // Null if nobody is waiting.

 private:
  int handle = -1;
};

}  // namespace cyborg
