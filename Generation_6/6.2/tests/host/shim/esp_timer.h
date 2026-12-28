#pragma once
#include <chrono>
#include <cstdint>
int64_t hostClockOffsetUs();
inline int64_t esp_timer_get_time() {
  static const auto start = std::chrono::steady_clock::now();
  return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start).count() + hostClockOffsetUs() + 1000000;
}
