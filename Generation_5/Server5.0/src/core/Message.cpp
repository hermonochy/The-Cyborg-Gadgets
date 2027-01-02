#include "Message.h"

#include <new>

namespace cyborg {

bool MessagePool::begin() {
  memory.reset(new (std::nothrow) uint8_t[blockCount * link::longestMessage]);
  if (!memory) return false;
  for (size_t index = 0; index < blockCount; ++index) free[index] = memory.get() + index * link::longestMessage;
  freeCount = blockCount;
  return true;
}

MessagePool::Block MessagePool::take(size_t leaveFree) {
  const std::lock_guard<std::mutex> lock(guard);
  return Block(freeCount > leaveFree ? free[--freeCount] : nullptr, Return{this});
}

size_t MessagePool::available() const {
  const std::lock_guard<std::mutex> lock(guard);
  return freeCount;
}

void MessagePool::giveBack(uint8_t* block) {
  const std::lock_guard<std::mutex> lock(guard);
  free[freeCount++] = block;
}

}  // namespace cyborg
