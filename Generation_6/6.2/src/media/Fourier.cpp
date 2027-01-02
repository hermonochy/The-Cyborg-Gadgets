#include "Fourier.h"

#ifdef ESP_PLATFORM
#include <esp_dsp.h>
#else
#include <cmath>
#include <utility>
#endif

namespace cyborg {

#ifdef ESP_PLATFORM

void fourierTransform(float* numbers, size_t count) {
  static const bool isReady = dsps_fft2r_init_fc32(nullptr, CONFIG_DSP_MAX_FFT_SIZE) == ESP_OK;
  if (!isReady) return;
  dsps_fft2r_fc32(numbers, static_cast<int>(count));
  dsps_bit_rev_fc32(numbers, static_cast<int>(count));
}

#else

void fourierTransform(float* numbers, size_t count) {
  for (size_t index = 1, mirrored = 0; index < count; ++index) {
    size_t bit = count >> 1;
    for (; mirrored & bit; bit >>= 1) mirrored ^= bit;
    mirrored ^= bit;
    if (index >= mirrored) continue;
    std::swap(numbers[index * 2], numbers[mirrored * 2]);
    std::swap(numbers[index * 2 + 1], numbers[mirrored * 2 + 1]);
  }
  for (size_t length = 2; length <= count; length *= 2) {
    const double angle = -2 * 3.14159265358979323846 / static_cast<double>(length);
    for (size_t offset = 0; offset < length / 2; ++offset) {
      const auto real = static_cast<float>(std::cos(angle * static_cast<double>(offset))), imaginary = static_cast<float>(std::sin(angle * static_cast<double>(offset)));
      for (size_t start = offset; start < count; start += length) {
        float* first = numbers + start * 2;
        float* second = first + length;
        const float turnedReal = second[0] * real - second[1] * imaginary, turnedImaginary = second[0] * imaginary + second[1] * real;
        second[0] = first[0] - turnedReal;
        second[1] = first[1] - turnedImaginary;
        first[0] += turnedReal;
        first[1] += turnedImaginary;
      }
    }
  }
}

#endif

}  // namespace cyborg
