#pragma once

#include <cstddef>
#include <cstdint>

namespace cyborg {

// Reads the size of a picture from its first bytes, as it will be seen: the camera's orientation tag counts.
// False when the format is unknown or the data ends too early.
bool readImageSize(const uint8_t* data, size_t length, int& width, int& height);

}  // namespace cyborg
