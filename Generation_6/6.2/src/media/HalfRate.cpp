#include "HalfRate.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace cyborg {

HalfRate::HalfRate() {
  constexpr float pi = 3.14159265f;
  constexpr float cutoff = 0.225f;  // Of the input rate; a little below the new limit of 0.25.
  float sum = 0;
  for (int index = 0; index < taps; ++index) {
    const float offset = static_cast<float>(index) - (taps - 1) / 2.0f;
    const float ideal = offset == 0 ? 2 * cutoff : std::sin(2 * pi * cutoff * offset) / (pi * offset);
    const float window = 0.42f - 0.5f * std::cos(2 * pi * (index + 0.5f) / taps) + 0.08f * std::cos(4 * pi * (index + 0.5f) / taps);
    weights[index] = ideal * window;
    sum += weights[index];
  }
  for (float& weight : weights) weight /= sum;
}

void HalfRate::reset() {
  std::fill(std::begin(history), std::end(history), 0.0f);
  newest = 0;
  skipsNext = false;
}

size_t HalfRate::process(const int16_t* input, size_t count, int16_t* output) {
  size_t produced = 0;
  for (size_t index = 0; index < count; ++index) {
    newest = newest == 0 ? taps - 1 : newest - 1;
    history[newest] = input[index];
    skipsNext = !skipsNext;
    if (!skipsNext) continue;
    float sum = 0;
    int position = newest;
    for (const float weight : weights) {
      sum += history[position] * weight;
      position = position + 1 == taps ? 0 : position + 1;
    }
    output[produced++] = static_cast<int16_t>(std::clamp(std::lround(sum), -32768L, 32767L));
  }
  return produced;
}

}  // namespace cyborg
