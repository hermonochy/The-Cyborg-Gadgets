#pragma once

namespace cyborg {

inline constexpr const char* firmwareName = "CyborgOS";
inline constexpr const char* firmwareVersion = "3.2.1";
inline constexpr const char* firmwareUserAgent = "CyborgOS/3.2 (ESP32-S3 watch)";
// What websites are told. The same for every watch, and nothing about its owner. "Mobile" asks for pages that suit a small screen.
inline constexpr const char* browserUserAgent = "Mozilla/5.0 (Mobile; small touch screen) CyborgOS/3.2";
inline constexpr const char* hardwareName = "ESP32-S3-Touch-AMOLED-2.06";

}  // namespace cyborg
