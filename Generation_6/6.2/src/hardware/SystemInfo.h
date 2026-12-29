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
bool lastResetWasLowVoltage();
// What the crash report in flash says, for a serial log or the About page. Reading it erases it.
std::string takeCrashReport();
// Restarts the watch, leaving such a report, when the calling task does not call feedWatchdog() for ten seconds.
void watchThisTask();
void feedWatchdog();
// Leaves internal RAM to the radios, which can use nothing else.
void keepInternalMemoryFree();
std::vector<TaskUsage> tasks();
void seedRandom();
void fillRandom(void* buffer, size_t length);
[[noreturn]] void restart();

}  // namespace systeminfo
}  // namespace cyborg
