#pragma once

#include <cstddef>

namespace cyborg {

// Transforms count complex numbers in place, stored as real and imaginary parts in turn. count is a power of two up
// to 4096. The watch uses the vector instructions of the ESP32-S3 through ESP-DSP; data must be aligned to 16 bytes.
void fourierTransform(float* numbers, size_t count);

}  // namespace cyborg
