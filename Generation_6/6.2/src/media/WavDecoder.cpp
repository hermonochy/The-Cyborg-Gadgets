#include "WavDecoder.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "ByteOrder.h"

namespace cyborg {

namespace {

constexpr size_t formatBytes16 = 16;
constexpr size_t longestFormatChunk = 64;

}  // namespace

WaveFormat parseWaveFormat(const uint8_t* data, size_t length) {
  WaveFormat format;
  if (length < formatBytes16) return format;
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
  const bool bitsValid = format.encoding == waveEncodingPcm
                             ? format.bitsPerSample == 8 || format.bitsPerSample == 16 || format.bitsPerSample == 24 || format.bitsPerSample == 32
                             : format.encoding == waveEncodingFloat && format.bitsPerSample == 32;
  return bitsValid && (format.channels == 1 || format.channels == 2) && format.sampleRate >= 8000 && format.sampleRate <= 96000 &&
         format.blockAlign == format.channels * format.bitsPerSample / 8;
}

void convertPcm(const WaveFormat& format, const uint8_t* source, size_t frames, int16_t* samples) {
  const size_t count = frames * format.channels;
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

bool WavDecoder::open(OpenFile source) {
  file = std::move(source);
  uint8_t header[12];
  if (file.read(header, sizeof(header)) != sizeof(header) || std::memcmp(header, "RIFF", 4) != 0 || std::memcmp(header + 8, "WAVE", 4) != 0) {
    return false;
  }
  uint32_t position = sizeof(header);
  while (position + 8 <= file.size()) {
    uint8_t chunk[8];
    if (!file.seek(position) || file.read(chunk, sizeof(chunk)) != sizeof(chunk)) return false;
    const uint32_t length = readLittle32(chunk + 4);
    position += sizeof(chunk);
    if (std::memcmp(chunk, "fmt ", 4) == 0) {
      uint8_t body[longestFormatChunk];
      const size_t received = file.read(body, std::min<size_t>(length, sizeof(body)));
      format = parseWaveFormat(body, received);
      if (!isPlayablePcm(format)) return false;
    } else if (std::memcmp(chunk, "data", 4) == 0) {
      if (format.sampleRate == 0) return false;
      dataStart = position;
      dataLength = std::min(length, file.size() - position);  // Interrupted recordings claim more than they hold.
      dataLength -= dataLength % format.blockAlign;
      break;
    }
    if (length > file.size() - position) return false;
    position += length + (length & 1);
  }
  if (dataStart == 0) return false;
  block = allocateLarge<uint8_t>(maximumBlockFrames * format.blockAlign);
  details.sampleRate = format.sampleRate;
  details.channels = static_cast<uint8_t>(format.channels);
  details.bitsPerSecond = format.sampleRate * format.blockAlign * 8;
  details.durationMs = static_cast<uint32_t>(static_cast<uint64_t>(dataLength / format.blockAlign) * 1000 / format.sampleRate);
  return block && file.seek(dataStart);
}

size_t WavDecoder::decode(int16_t* samples) {
  const size_t wanted = std::min<size_t>(maximumBlockFrames * format.blockAlign, dataLength - dataPosition);
  const size_t frames = file.read(block.get(), wanted) / format.blockAlign;
  dataPosition += frames * format.blockAlign;
  convertPcm(format, block.get(), frames, samples);
  return frames;
}

bool WavDecoder::seek(uint32_t milliseconds) {
  const uint64_t frame = static_cast<uint64_t>(milliseconds) * format.sampleRate / 1000;
  dataPosition = static_cast<uint32_t>(std::min<uint64_t>(frame * format.blockAlign, dataLength));
  return file.seek(dataStart + dataPosition);
}

}  // namespace cyborg
