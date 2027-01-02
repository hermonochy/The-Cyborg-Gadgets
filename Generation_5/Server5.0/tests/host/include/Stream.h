#pragma once

#include <cstddef>
#include <cstdint>

// As much of the Arduino core's Stream as MediaStream builds on.
class Stream {
 public:
  virtual ~Stream() = default;
  virtual int available() = 0;
  virtual int read() = 0;
  virtual int peek() = 0;
  virtual size_t write(uint8_t) = 0;
  virtual size_t readBytes(char*, size_t) { return 0; }
  virtual size_t readBytes(uint8_t*, size_t) { return 0; }
  void setTimeout(unsigned long ms) { timeoutMs = ms; }
  unsigned long getTimeout() { return timeoutMs; }

 private:
  unsigned long timeoutMs = 1'000;
};
