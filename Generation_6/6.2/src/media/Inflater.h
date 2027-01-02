#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>

#include "../core/Memory.h"

namespace cyborg {

// Unpacks gzip or zlib data as it arrives, which is how web servers send most pages.
class Inflater {
 public:
  using Sink = std::function<bool(const uint8_t* data, size_t length)>;

  Inflater() = default;
  ~Inflater();
  Inflater(const Inflater&) = delete;
  Inflater& operator=(const Inflater&) = delete;

  // False when the data is damaged, memory runs out or the sink refuses.
  bool write(const uint8_t* data, size_t length, const Sink& sink);
  bool isFinished() const { return finished; }

 private:
  bool skipHeader(const uint8_t*& data, size_t& length);

  void* state = nullptr;
  HeapArray<uint8_t> window;
  size_t position = 0;
  bool finished = false;
  bool isZlib = false;
  // The gzip header can be cut anywhere, so it is read byte by byte.
  int headerStep = 0;
  uint8_t flags = 0;
  uint32_t toSkip = 0;
  uint8_t first = 0;
};

}  // namespace cyborg
