#pragma once

#include "AudioDecoder.h"

namespace cyborg {

struct WaveFormat {
  uint16_t encoding = 0;  // 1 PCM, 3 float, 0x55 MP3
  uint16_t channels = 0;
  uint32_t sampleRate = 0;
  uint32_t bytesPerSecond = 0;
  uint16_t blockAlign = 0;
  uint16_t bitsPerSample = 0;
};

inline constexpr uint16_t waveEncodingPcm = 1;
inline constexpr uint16_t waveEncodingFloat = 3;
inline constexpr uint16_t waveEncodingMp3 = 0x55;
inline constexpr uint16_t waveEncodingExtensible = 0xFFFE;

WaveFormat parseWaveFormat(const uint8_t* data, size_t length);  // The body of a "fmt " chunk or AVI strf chunk.
bool isPlayablePcm(const WaveFormat& format);
void convertPcm(const WaveFormat& format, const uint8_t* source, size_t frames, int16_t* samples);

// PCM of 8, 16, 24 or 32 bits and 32-bit float, mono or stereo, 8 to 96 kHz.
class WavDecoder : public AudioDecoder {
 public:
  bool open(OpenFile source) override;
  size_t decode(int16_t* samples) override;
  bool seek(uint32_t milliseconds) override;

 private:
  OpenFile file;
  WaveFormat format;
  uint32_t dataStart = 0;
  uint32_t dataLength = 0;
  uint32_t dataPosition = 0;
  HeapArray<uint8_t> block;
};

}  // namespace cyborg
