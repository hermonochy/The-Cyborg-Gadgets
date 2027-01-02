#pragma once

#include <cstddef>
#include <cstdint>

// The few things that differ between the chip and the tests on a PC.
namespace cyborg {

uint32_t uptimeMs();  // Runs on through light sleep and starts again after deep sleep.
uint64_t uptimeUs();
void fillRandom(void* target, size_t length);
void writeToSerial(const char* text);
int readFromSerial();  // -1 without input.
void feedWatchdog();

// A moment to come. Counted in 64 bits, because 32 bits of milliseconds start over after seven weeks.
class Deadline {
 public:
  void set(uint32_t inMs) { atUs = uptimeUs() + inMs * 1000ULL; }
  void clear() { atUs = 0; }
  bool isAhead() const { return uptimeUs() < atUs; }
  uint32_t leftMs() const { return isAhead() ? static_cast<uint32_t>((atUs - uptimeUs()) / 1000) : 0; }

 private:
  uint64_t atUs = 0;
};

// Lets one task sleep until another one or an interrupt wakes it.
class Signal {
 public:
  void begin();  // By the task that will wait.
  void wait(uint32_t longestMs);
  void raise();
  void raiseFromInterrupt();

 private:
  void* waiter = nullptr;
};

}  // namespace cyborg
