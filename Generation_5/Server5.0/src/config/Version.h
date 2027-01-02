#pragma once

#include <cstdint>

namespace cyborg {

inline constexpr const char* firmwareName = "Server 5.0";
inline constexpr const char* firmwareVersion = "1.1.0";
// Stands in every build. An update without it is not a firmware for this server.
inline constexpr const char* firmwareMark = "CYBORG-GADGETS/SERVER-5.0/ESP32-C3";

}  // namespace cyborg
