#include "WavDecoder.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "ByteOrder.h"

namespace cyborg {

namespace {

constexpr size_t longestFormatChunk = 64;

// AIFF stores its sample rate as an 80-bit float.
uint32_t readExtended(const uint8_t* data) {
  const int exponent = (data[0] << 8 | data[1]) - 16383;
  const uint32_t mantissa = readBig32(data + 2);
  return exponent < 0 || exponent > 30 ? 0 : mantissa >> (31 - exponent);
}

}  // namespace

bool WavDecoder::open(OpenFile source) {
  file = std::move(source);
  uint8_t header[12];
  if (file.read(header, sizeof(header)) != sizeof(header)) return false;
  if (std::memcmp(header, "RIFF", 4) == 0 && std::memcmp(header + 8, "WAVE", 4) == 0) return readWave() && finishOpening();
  if (std::memcmp(header, "FORM", 4) == 0 && std::memcmp(header + 8, "AIF", 3) == 0) return readAiff() && finishOpening();
  return false;
}

bool WavDecoder::readWave() {
  uint32_t position = 12;
  while (position + 8 <= file.size()) {
    uint8_t chunk[8];
    if (!file.seek(position) || file.read(chunk, sizeof(chunk)) != sizeof(chunk)) return false;
    const uint32_t length = readLittle32(chunk + 4);
    position += sizeof(chunk);
    if (std::memcmp(chunk, "fmt ", 4) == 0) {
      uint8_t body[longestFormatChunk];
      const size_t received = file.read(body, std::min<size_t>(length, sizeof(body)));
      format.wave = parseWaveFormat(body, received);
      format.coding = isPlayablePcm(format.wave) ? AudioCoding::Pcm : isPlayableIma(format.wave) ? AudioCoding::Ima : AudioCoding::None;
      if (format.coding == AudioCoding::None) return false;
    } else if (std::memcmp(chunk, "data", 4) == 0) {
      dataStart = position;
      dataLength = std::min(length, file.size() - position);  // Interrupted recordings claim more than they hold.
      return true;
    }
    if (length > file.size() - position) return false;
    position += length + (length & 1);
  }
  return false;
}

bool WavDecoder::readAiff() {
  uint32_t position = 12;
  while (position + 8 <= file.size()) {
    uint8_t chunk[8];
    if (!file.seek(position) || file.read(chunk, sizeof(chunk)) != sizeof(chunk)) return false;
    const uint32_t length = readBig32(chunk + 4);
    position += sizeof(chunk);
    if (std::memcmp(chunk, "COMM", 4) == 0) {
      uint8_t body[22] = {};
      const size_t received = file.read(body, std::min<size_t>(length, sizeof(body)));
      if (received < 18) return false;
      WaveFormat& wave = format.wave;
      wave.encoding = waveEncodingPcm;
      wave.channels = static_cast<uint16_t>(body[0] << 8 | body[1]);
      wave.bitsPerSample = static_cast<uint16_t>((body[6] << 8 | body[7]) + 7) / 8 * 8;
      wave.sampleRate = readExtended(body + 8);
      wave.blockAlign = static_cast<uint16_t>(wave.channels * wave.bitsPerSample / 8);
      format.isBigEndian = true;
      if (received >= 22) {
        const uint8_t* kind = body + 18;
        if (std::memcmp(kind, "sowt", 4) == 0) {
          format.isBigEndian = false;
        } else if (std::memcmp(kind, "fl32", 4) == 0 || std::memcmp(kind, "FL32", 4) == 0) {
          wave.encoding = waveEncodingFloat;
        } else if (std::memcmp(kind, "NONE", 4) != 0 && std::memcmp(kind, "twos", 4) != 0) {
          return false;
        }
      }
      if (!isPlayablePcm(wave)) return false;
      format.coding = AudioCoding::Pcm;
    } else if (std::memcmp(chunk, "SSND", 4) == 0 && length >= 8) {
      uint8_t offset[4];
      if (file.read(offset, sizeof(offset)) != sizeof(offset)) return false;
      dataStart = position + 8 + readBig32(offset);
      if (dataStart > file.size()) return false;
      dataLength = std::min(length - 8, file.size() - dataStart);
      if (format.coding != AudioCoding::None) return true;
    }
    if (format.coding != AudioCoding::None && dataStart > 0) return true;
    if (length > file.size() - position) return false;
    position += length + (length & 1);
  }
  return false;
}

bool WavDecoder::finishOpening() {
  if (format.coding == AudioCoding::None || dataStart == 0) return false;
  dataLength -= static_cast<uint32_t>(dataLength % unitBytes());
  unitsPerBlock = std::max<size_t>(1, std::min<size_t>(maximumBlockFrames, 1024) / unitFrames());
  if (unitFrames() > maximumBlockFrames) return false;
  decoder = createPacketDecoder(format);
  block = allocateLarge<uint8_t>(unitsPerBlock * unitBytes());
  details.sampleRate = format.wave.sampleRate;
  details.channels = static_cast<uint8_t>(format.wave.channels);
  const uint64_t frames = static_cast<uint64_t>(dataLength / unitBytes()) * unitFrames();
  details.bitsPerSecond = static_cast<uint32_t>(static_cast<uint64_t>(format.wave.sampleRate) * unitBytes() * 8 / unitFrames());
  details.durationMs = static_cast<uint32_t>(frames * 1000 / format.wave.sampleRate);
  return decoder && block && file.seek(dataStart);
}

size_t WavDecoder::decode(int16_t* samples) {
  const size_t wanted = std::min<size_t>(unitsPerBlock * unitBytes(), dataLength - dataPosition);
  const size_t received = file.read(block.get(), wanted) / unitBytes() * unitBytes();
  dataPosition += static_cast<uint32_t>(received);
  size_t frames = 0;
  decoder->decode(block.get(), received, [&](const PacketDecoder::Sound& sound) {
    std::memcpy(samples + frames * sound.channels, sound.samples, sound.frames * sound.channels * sizeof(int16_t));
    frames += sound.frames;
    return true;
  });
  return frames;
}

bool WavDecoder::seek(uint32_t milliseconds) {
  const uint64_t unit = static_cast<uint64_t>(milliseconds) * format.wave.sampleRate / 1000 / unitFrames();
  dataPosition = static_cast<uint32_t>(std::min<uint64_t>(unit * unitBytes(), dataLength));
  return file.seek(dataStart + dataPosition);
}

}  // namespace cyborg
