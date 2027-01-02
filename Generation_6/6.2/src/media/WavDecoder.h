#pragma once

#include "AudioDecoder.h"
#include "AudioFormat.h"
#include "PacketDecoder.h"

namespace cyborg {

// WAV and AIFF files. See isPlayablePcm() and isPlayableIma() for what may be in them.
class WavDecoder : public AudioDecoder {
 public:
  bool open(OpenFile source) override;
  size_t decode(int16_t* samples) override;
  bool seek(uint32_t milliseconds) override;

 private:
  bool readWave();
  bool readAiff();
  bool finishOpening();
  size_t unitBytes() const { return format.wave.blockAlign; }
  size_t unitFrames() const { return format.coding == AudioCoding::Ima ? imaFramesPerBlock(format.wave) : 1; }

  OpenFile file;
  AudioFormat format;
  std::unique_ptr<PacketDecoder> decoder;
  uint32_t dataStart = 0;
  uint32_t dataLength = 0;
  uint32_t dataPosition = 0;
  size_t unitsPerBlock = 0;
  HeapArray<uint8_t> block;
};

}  // namespace cyborg
