#pragma once

#include <array>
#include <memory>
#include <mutex>

#include "../link/Message.h"

namespace cyborg {

// Room for whole messages, taken once at the start. Requests and answers of any number of transfers use the same few
// blocks, so that memory neither runs out nor falls into pieces over months.
class MessagePool {
 public:
  static constexpr size_t blockCount = 12;

  struct Return {
    MessagePool* pool = nullptr;
    void operator()(uint8_t* block) const { pool->giveBack(block); }
  };
  using Block = std::unique_ptr<uint8_t[], Return>;

  bool begin();
  Block take(size_t leaveFree = 0);  // Empty when no more than leaveFree blocks are left. From any task.
  size_t available() const;

 private:
  void giveBack(uint8_t* block);

  std::unique_ptr<uint8_t[]> memory;
  mutable std::mutex guard;
  std::array<uint8_t*, blockCount> free{};
  size_t freeCount = 0;
};

struct Message {
  MessagePool::Block block;
  size_t length = 0;
  bool endsRequest = false;  // The last answer to a request that was taken in.

  link::Header header() const { return link::readHeader(block.get()); }
  const uint8_t* payload() const { return block.get() + link::headerSize; }
};

}  // namespace cyborg
