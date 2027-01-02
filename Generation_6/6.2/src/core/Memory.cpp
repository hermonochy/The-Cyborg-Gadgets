#include "Memory.h"

#ifdef ARDUINO_ARCH_ESP32

#include <esp_memory_utils.h>

#include <cstdlib>

// Pages and documents are made of many thousands of little things, which would soon fill the internal memory that
// everything else needs, too. So whatever a task makes whose own stack is in PSRAM goes there as well, whatever its size.
void* operator new(size_t size) {
  const char here = 0;
  if (size == 0) size = 1;
  if (esp_ptr_external_ram(&here)) {
    if (void* memory = heap_caps_malloc(size, MALLOC_CAP_SPIRAM)) return memory;
  }
  if (void* memory = std::malloc(size)) return memory;
  throw std::bad_alloc();
}

#endif
