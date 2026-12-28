#pragma once

#include "AudioDecoder.h"

namespace cyborg {

// One MP3 stream decoded frame by frame with the Helix decoder that ships in the ESP32 core.
class Mp3FrameDecoder {
 public:
  static constexpr size_t longestFrame = 1940;

  struct Result {
    size_t frames = 0;
    uint8_t channels = 0;
    uint32_t sampleRate = 0;
    uint32_t bitsPerSecond = 0;
  };

  Mp3FrameDecoder() = default;
  ~Mp3FrameDecoder() { release(); }
  Mp3FrameDecoder(const Mp3FrameDecoder&) = delete;
  Mp3FrameDecoder& operator=(const Mp3FrameDecoder&) = delete;

  bool reset();  // Also creates the decoder.
  // Decodes the next frame. Advances data past what was used; returns zero frames when more data is needed.
  Result decode(uint8_t*& data, size_t& length, int16_t* samples);

 private:
  void release();
  void* handle = nullptr;
};

// MPEG 1, 2 and 2.5 Layer III. Durations are exact with a Xing or Info header and estimated otherwise.
class Mp3Decoder : public AudioDecoder {
 public:
  bool open(OpenFile source) override;
  size_t decode(int16_t* samples) override;
  bool seek(uint32_t milliseconds) override;

 private:
  static constexpr size_t bufferBytes = 8192;

  void readTags();
  bool readFirstFrame();
  void readVariableRateHeader(const uint8_t* frame, size_t length, uint32_t sampleRate, bool isMpeg1, bool isMono);
  bool refill();

  OpenFile file;
  Mp3FrameDecoder decoder;
  HeapArray<uint8_t> buffer;
  uint8_t* cursor = nullptr;
  size_t remaining = 0;
  uint32_t audioStart = 0;
  uint8_t seekTable[100] = {};
  bool hasSeekTable = false;
};

bool looksLikeMp3(const uint8_t* data, size_t length);

}  // namespace cyborg
