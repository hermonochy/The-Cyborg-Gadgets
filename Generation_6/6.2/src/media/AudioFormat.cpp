#include "AudioFormat.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "ByteOrder.h"

namespace cyborg {

namespace {

constexpr size_t shortestFormat = 16;

int16_t fromAlaw(uint8_t value) {
  value ^= 0x55;
  const int exponent = value >> 4 & 7;
  int level = ((value & 15) << 4) + 8;
  if (exponent > 0) level = (level + 256) << (exponent - 1);
  return static_cast<int16_t>(value & 0x80 ? level : -level);
}

int16_t fromMulaw(uint8_t value) {
  value = static_cast<uint8_t>(~value);
  const int level = ((((value & 15) << 3) + 132) << (value >> 4 & 7)) - 132;
  return static_cast<int16_t>(value & 0x80 ? -level : level);
}

constexpr int16_t imaSteps[89] = {7,    8,    9,    10,   11,   12,   13,   14,   16,   17,   19,    21,    23,    25,    28,    31,    34,   37,
                                  41,   45,   50,   55,   60,   66,   73,   80,   88,   97,   107,   118,   130,   143,   157,   173,   190,  209,
                                  230,  253,  279,  307,  337,  371,  408,  449,  494,  544,  598,   658,   724,   796,   876,   963,   1060, 1166,
                                  1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327,  3660,  4026,  4428,  4871,  5358,  5894, 6484,
                                  7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
constexpr int8_t imaMoves[8] = {-1, -1, -1, -1, 2, 4, 6, 8};

struct ImaState {
  int level;
  int step;
  int16_t next(int code) {
    const int size = imaSteps[step];
    int change = size >> 3;
    if (code & 1) change += size >> 2;
    if (code & 2) change += size >> 1;
    if (code & 4) change += size;
    level = std::clamp(code & 8 ? level - change : level + change, -32768, 32767);
    step = std::clamp(step + imaMoves[code & 7], 0, 88);
    return static_cast<int16_t>(level);
  }
};

}  // namespace

const char* nameOf(AudioCoding coding) {
  static constexpr const char* names[] = {"no sound", "PCM", "IMA ADPCM", "MP3", "MP2", "AAC", "Opus"};
  return names[static_cast<int>(coding)];
}

WaveFormat parseWaveFormat(const uint8_t* data, size_t length) {
  WaveFormat format;
  if (length < shortestFormat) return format;
  format.encoding = readLittle16(data);
  format.channels = readLittle16(data + 2);
  format.sampleRate = readLittle32(data + 4);
  format.bytesPerSecond = readLittle32(data + 8);
  format.blockAlign = readLittle16(data + 12);
  format.bitsPerSample = readLittle16(data + 14);
  if (format.encoding == waveEncodingExtensible && length >= 26) format.encoding = readLittle16(data + 24);
  return format;
}

bool isPlayablePcm(const WaveFormat& format) {
  const int bits = format.bitsPerSample;
  const bool isKnown = (format.encoding == waveEncodingPcm && (bits == 8 || bits == 16 || bits == 24 || bits == 32)) ||
                       (format.encoding == waveEncodingFloat && bits == 32) ||
                       ((format.encoding == waveEncodingAlaw || format.encoding == waveEncodingMulaw) && bits == 8);
  return isKnown && (format.channels == 1 || format.channels == 2) && format.sampleRate >= 8000 && format.sampleRate <= 96000 &&
         format.blockAlign == format.channels * bits / 8;
}

bool isPlayableIma(const WaveFormat& format) {
  return format.encoding == waveEncodingIma && format.bitsPerSample == 4 && (format.channels == 1 || format.channels == 2) && format.sampleRate >= 8000 &&
         format.sampleRate <= 96000 && format.blockAlign > 4 * format.channels && format.blockAlign <= 4096 && format.blockAlign % (4 * format.channels) == 0;
}

void convertPcm(const WaveFormat& format, const uint8_t* source, size_t frames, int16_t* samples) {
  const size_t count = frames * format.channels;
  if (format.encoding == waveEncodingAlaw || format.encoding == waveEncodingMulaw) {
    for (size_t index = 0; index < count; ++index) samples[index] = format.encoding == waveEncodingAlaw ? fromAlaw(source[index]) : fromMulaw(source[index]);
    return;
  }
  switch (format.bitsPerSample) {
    case 8:
      for (size_t index = 0; index < count; ++index) samples[index] = static_cast<int16_t>((source[index] - 128) << 8);
      break;
    case 16:
      std::memcpy(samples, source, count * 2);
      break;
    case 24:
      for (size_t index = 0; index < count; ++index) samples[index] = static_cast<int16_t>(readLittle16(source + index * 3 + 1));
      break;
    default:
      for (size_t index = 0; index < count; ++index) {
        const uint32_t bits = readLittle32(source + index * 4);
        if (format.encoding == waveEncodingPcm) {
          samples[index] = static_cast<int16_t>(bits >> 16);
        } else {
          float value;
          std::memcpy(&value, &bits, sizeof(value));
          samples[index] = std::isfinite(value) ? static_cast<int16_t>(std::clamp(value, -1.0f, 1.0f) * 32767) : 0;
        }
      }
      break;
  }
}

size_t imaFramesPerBlock(const WaveFormat& format) { return static_cast<size_t>(format.blockAlign - 4 * format.channels) * 2 / format.channels + 1; }

void decodeImaBlock(const WaveFormat& format, const uint8_t* block, int16_t* samples) {
  const int channels = format.channels;
  ImaState states[2];
  for (int channel = 0; channel < channels; ++channel) {
    states[channel] = {static_cast<int16_t>(readLittle16(block + channel * 4)), std::min<int>(block[channel * 4 + 2], 88)};
    samples[channel] = static_cast<int16_t>(states[channel].level);
  }
  const uint8_t* data = block + 4 * channels;
  const uint8_t* end = block + format.blockAlign;
  // Eight samples of one channel, then eight of the other.
  for (int16_t* target = samples + channels; data < end; target += 8 * channels) {
    for (int channel = 0; channel < channels; ++channel) {
      for (int index = 0; index < 8; ++index) {
        const int code = data[index / 2] >> (index % 2 * 4) & 15;
        target[index * channels + channel] = states[channel].next(code);
      }
      data += 4;
    }
  }
}

}  // namespace cyborg
