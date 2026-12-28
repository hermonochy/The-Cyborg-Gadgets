#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace cyborg {

struct MemoryUsage {
  size_t total = 0;
  size_t free = 0;
  size_t largestBlock = 0;
  size_t lowestFree = 0;
};

struct TaskUsage {
  std::string name;
  uint8_t core = 0;
  uint8_t priority = 0;
  uint32_t freeStackBytes = 0;
  uint8_t cpuPercent = 0;  // Of one core, since the previous call.
};

namespace systeminfo {

MemoryUsage internalMemory();
MemoryUsage largeMemory();
uint32_t cpuMegahertz();
void setCpuMegahertz(uint32_t megahertz);
uint64_t flashBytes();
uint32_t firmwareBytes();
uint32_t firmwareSlotBytes();
std::string chipDescription();
std::string frameworkVersion();
const char* resetReason();
std::vector<TaskUsage> tasks();
void seedRandom();
void fillRandom(void* buffer, size_t length);
// Arduino restarts the chip when core 0 has no idle moment for five seconds. Decoding a large picture may take longer.
void allowLongBackgroundWork();
[[noreturn]] void restart();

}  // namespace systeminfo
}  // namespace cyborg
