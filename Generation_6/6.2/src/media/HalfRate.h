#pragma once

#include <cstddef>
#include <cstdint>

namespace cyborg {

// Halves the sample rate of a mono stream after removing what the lower rate cannot carry.
class HalfRate {
 public:
  HalfRate();
  size_t process(const int16_t* input, size_t count, int16_t* output);  // Output may be the input.
  void reset();

 private:
  static constexpr int taps = 23;
  float weights[taps] = {};
  float history[taps] = {};
  int newest = 0;
  bool skipsNext = false;
};

}  // namespace cyborg
