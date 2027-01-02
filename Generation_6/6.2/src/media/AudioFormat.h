#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "../core/Memory.h"

namespace cyborg {

struct WaveFormat {
  uint16_t encoding = 0;  // As in WAV files: 1 PCM, 3 float, 6 A-law, 7 µ-law, 0x11 IMA ADPCM, 0x55 MP3
  uint16_t channels = 0;
  uint32_t sampleRate = 0;
  uint32_t bytesPerSecond = 0;
  uint16_t blockAlign = 0;
  uint16_t bitsPerSample = 0;
};

inline constexpr uint16_t waveEncodingPcm = 1;
inline constexpr uint16_t waveEncodingFloat = 3;
inline constexpr uint16_t waveEncodingAlaw = 6;
inline constexpr uint16_t waveEncodingMulaw = 7;
inline constexpr uint16_t waveEncodingIma = 0x11;
inline constexpr uint16_t waveEncodingMp3 = 0x55;
inline constexpr uint16_t waveEncodingAac = 0xFF;
inline constexpr uint16_t waveEncodingExtensible = 0xFFFE;

WaveFormat parseWaveFormat(const uint8_t* data, size_t length);  // The body of a "fmt " chunk or AVI strf chunk.
bool isPlayablePcm(const WaveFormat& format);  // PCM of 8 to 32 bits, 32-bit float, A-law or µ-law, mono or stereo, 8 to 96 kHz.
bool isPlayableIma(const WaveFormat& format);
void convertPcm(const WaveFormat& format, const uint8_t* source, size_t frames, int16_t* samples);
size_t imaFramesPerBlock(const WaveFormat& format);
void decodeImaBlock(const WaveFormat& format, const uint8_t* block, int16_t* samples);

enum class AudioCoding : uint8_t { None, Pcm, Ima, Mp3, Mp2, Aac, Opus };
const char* nameOf(AudioCoding coding);

// How a container describes its sound.
struct AudioFormat {
  AudioCoding coding = AudioCoding::None;
  WaveFormat wave;               // Rate and channels for every coding, the rest for PCM and IMA ADPCM.
  bool isBigEndian = false;      // PCM in QuickTime and AIFF files.
  std::vector<uint8_t> setup;    // AAC: AudioSpecificConfig. Opus: the identification header.
};

}  // namespace cyborg
