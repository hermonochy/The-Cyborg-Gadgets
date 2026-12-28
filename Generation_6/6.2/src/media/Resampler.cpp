#include "Resampler.h"

namespace cyborg {

namespace {
constexpr uint32_t one = 65536;
}

void Resampler::configure(uint32_t sourceRate, uint8_t sourceChannels, uint32_t targetRate) {
  channels = sourceChannels;
  step = static_cast<uint32_t>((static_cast<uint64_t>(sourceRate) << 16) / targetRate);
  position = one;
  previous[0] = previous[1] = current[0] = current[1] = 0;
}

size_t Resampler::process(const int16_t* input, size_t inputFrames, size_t& consumed, int16_t* output, size_t outputFrames) {
  size_t used = 0, produced = 0;
  while (produced < outputFrames) {
    while (position >= one) {
      if (used == inputFrames) {
        consumed = used;
        return produced;
      }
      previous[0] = current[0];
      previous[1] = current[1];
      current[0] = input[used * channels];
      current[1] = channels > 1 ? input[used * channels + 1] : current[0];
      ++used;
      position -= one;
    }
    for (int side = 0; side < 2; ++side) {
      const int32_t difference = current[side] - previous[side];
      output[produced * 2 + side] = static_cast<int16_t>(previous[side] + ((difference * static_cast<int64_t>(position)) >> 16));
    }
    ++produced;
    position += step;
  }
  consumed = used;
  return produced;
}

}  // namespace cyborg
