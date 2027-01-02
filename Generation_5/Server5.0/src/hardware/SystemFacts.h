#pragma once

#include <cstdint>

namespace cyborg::systemfacts {

uint32_t freeMemory();
uint32_t lowestFreeMemory();     // Since the start.
uint32_t largestFreeBlock();
uint16_t batteryMillivolts();    // 0 if it cannot be measured.
void limitProcessor(bool isSlow);  // 80 instead of 160 MHz.

}  // namespace cyborg::systemfacts
