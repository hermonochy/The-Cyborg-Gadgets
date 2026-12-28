#pragma once

#include <cstddef>
#include <cstdint>

namespace cyborg {

// Converts mono or stereo 16-bit audio at any rate to stereo at the codec's rate by linear interpolation.
// Its state carries over between calls, so a stream can be fed in blocks of any size.
class Resampler {
 public:
  void configure(uint32_t sourceRate, uint8_t sourceChannels, uint32_t targetRate);
  uint8_t sourceChannels() const { return channels; }

  // Consumes input until it runs out or the output is full. Returns frames written; consumed reports frames used.
  size_t process(const int16_t* input, size_t inputFrames, size_t& consumed, int16_t* output, size_t outputFrames);

 private:
  uint8_t channels = 2;
  uint32_t step = 65536;      // Source frames per output frame, 16.16 fixed point.
  uint32_t position = 65536;  // Distance from the previous frame to the output point; one means "load a frame first".
  int16_t previous[2] = {0, 0};
  int16_t current[2] = {0, 0};
};

}  // namespace cyborg
