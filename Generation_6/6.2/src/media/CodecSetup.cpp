#include "CodecSetup.h"

#include <algorithm>
#include <cstring>

#include "ByteOrder.h"

namespace cyborg {

namespace {
constexpr uint32_t aacRates[] = {96000, 88200, 64000, 48000, 44100, 32000, 24000, 22050, 16000, 12000, 11025, 8000, 7350};
constexpr uint8_t startCode[4] = {0, 0, 0, 1};
}  // namespace

H264Setup parseH264Setup(const uint8_t* data, size_t length) {
  H264Setup setup;
  if (length < 7) return setup;
  setup.isValid = true;
  const bool usesFourBytes = (data[4] & 3) == 3;
  setup.isPlayable = usesFourBytes && (data[1] == 66 || (data[1] == 77 && data[2] & 0x80));
  size_t at = 5;
  for (int kind = 0; kind < 2 && at < length; ++kind) {
    for (int left = data[at++] & (kind == 0 ? 31 : 255); left > 0 && at + 2 <= length; --left) {
      const size_t size = static_cast<size_t>(data[at]) << 8 | data[at + 1];
      at += 2;
      if (at + size > length) return setup;
      setup.parameters.insert(setup.parameters.end(), startCode, startCode + 4);
      setup.parameters.insert(setup.parameters.end(), data + at, data + at + size);
      at += size;
    }
  }
  return setup;
}

void lengthsToStartCodes(uint8_t* data, size_t length) {
  for (size_t at = 0; at + 4 <= length;) {
    const uint32_t size = readBig32(data + at);
    std::memcpy(data + at, startCode, 4);
    if (size > length - at - 4) return;
    at += 4 + size;
  }
}

void parseAacSetup(const uint8_t* data, size_t length, AudioFormat& format, std::string& problem) {
  if (length < 2) return;
  const int objectType = data[0] >> 3, rateIndex = (data[0] & 7) << 1 | data[1] >> 7, channels = data[1] >> 3 & 15;
  // 2 is AAC-LC; 5 and 29 are HE-AAC, whose core is AAC-LC too.
  if (objectType != 2 && objectType != 5 && objectType != 29) {
    problem = "Its kind of AAC sound is not supported.";
  } else if (channels > 2) {
    problem = "Its sound has more than two channels.";
  } else if (channels >= 1 && rateIndex < static_cast<int>(std::size(aacRates))) {
    format.coding = AudioCoding::Aac;
    format.wave.sampleRate = aacRates[rateIndex];
    format.wave.channels = static_cast<uint16_t>(channels);
    format.setup.assign(data, data + length);
  }
}

}  // namespace cyborg
