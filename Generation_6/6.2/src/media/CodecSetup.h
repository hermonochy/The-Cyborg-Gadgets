#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "AudioFormat.h"

namespace cyborg {

struct H264Setup {
  bool isValid = false;
  bool isPlayable = false;          // Baseline, or a stream that promises to keep to what Baseline and Main have in common.
  std::vector<uint8_t> parameters;  // The parameter sets with start codes.
};
H264Setup parseH264Setup(const uint8_t* data, size_t length);  // The "avcC" record of MP4 and Matroska files.
// Those files put a length of four bytes before every unit; the decoder wants a start code there.
void lengthsToStartCodes(uint8_t* data, size_t length);

// An AAC "AudioSpecificConfig". Fills in the format, or explains what is wrong with it.
void parseAacSetup(const uint8_t* data, size_t length, AudioFormat& format, std::string& problem);

}  // namespace cyborg
