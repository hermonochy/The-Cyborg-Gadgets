#include "SystemFacts.h"

#include <Arduino.h>
#include <esp_heap_caps.h>

#include "../config/Board.h"

namespace cyborg::systemfacts {

uint32_t freeMemory() { return heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT); }
uint32_t lowestFreeMemory() { return heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT); }
uint32_t largestFreeBlock() { return heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT); }

uint16_t batteryMillivolts() {
  if (board::batteryPin < 0) return 0;
  return static_cast<uint16_t>(static_cast<float>(analogReadMilliVolts(static_cast<uint8_t>(board::batteryPin))) * board::batteryDivider);
}

void limitProcessor(bool isSlow) { setCpuFrequencyMhz(isSlow ? 80 : 160); }

}  // namespace cyborg::systemfacts
