#include "Retained.h"

#include <esp_attr.h>

#include <new>

namespace cyborg {

namespace {

constexpr uint64_t markOfThisLayout = 0x4359424F52473501;  // To be changed together with the structure.

// Not cleared at any start. After connecting the battery it holds noise, which the mark tells apart. Plain bytes, because
// an object with default values would be filled with them by its constructor at every start.
RTC_NOINIT_ATTR uint64_t mark;
RTC_NOINIT_ATTR alignas(Retained) uint8_t content[sizeof(Retained)];

}  // namespace

Retained& retained() {
  if (mark != markOfThisLayout) forgetRetained();
  return *std::launder(reinterpret_cast<Retained*>(content));
}

void forgetRetained() {
  new (content) Retained();
  mark = markOfThisLayout;
}

}  // namespace cyborg
