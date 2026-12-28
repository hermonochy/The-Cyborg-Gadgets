#pragma once

#include <cstdint>

namespace cyborg {

inline uint16_t readLittle16(const uint8_t* data) { return static_cast<uint16_t>(data[0] | data[1] << 8); }
inline uint32_t readLittle32(const uint8_t* data) {
  return static_cast<uint32_t>(data[0]) | static_cast<uint32_t>(data[1]) << 8 | static_cast<uint32_t>(data[2]) << 16 |
         static_cast<uint32_t>(data[3]) << 24;
}
inline uint32_t readBig32(const uint8_t* data) {
  return static_cast<uint32_t>(data[0]) << 24 | static_cast<uint32_t>(data[1]) << 16 | static_cast<uint32_t>(data[2]) << 8 | data[3];
}
inline void writeLittle16(uint8_t* data, uint16_t value) {
  data[0] = static_cast<uint8_t>(value);
  data[1] = static_cast<uint8_t>(value >> 8);
}
inline void writeLittle32(uint8_t* data, uint32_t value) {
  for (int byte = 0; byte < 4; ++byte) data[byte] = static_cast<uint8_t>(value >> (8 * byte));
}

}  // namespace cyborg
