#pragma once
#include <cstdint>
#include <cstdio>
#include <string>
#include "esp_timer.h"
inline unsigned long millis() { return static_cast<unsigned long>(esp_timer_get_time() / 1000); }
extern bool hostLogEnabled;
struct HostSerial {
  void println(const char* text) {
    if (hostLogEnabled) fprintf(stderr, "%s\n", text);
  }
  void begin(int) {}
  void flush() {}
};
extern HostSerial Serial;
