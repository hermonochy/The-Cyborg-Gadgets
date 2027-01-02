#pragma once

#include <cstdint>

namespace cyborg {

// Something that needs the internet now and then. It is started while the server is connected and must not block.
class NetworkTask {
 public:
  enum class State : uint8_t { Working, Done, Failed };

  virtual ~NetworkTask() = default;
  virtual const char* name() const = 0;
  virtual bool isDue() const = 0;
  virtual void start() = 0;
  virtual State state() = 0;  // Asked every few milliseconds after start().
  virtual void stop() {}
  virtual bool isPatient() const { return false; }  // May stay at work for as long as it likes.
};

}  // namespace cyborg
